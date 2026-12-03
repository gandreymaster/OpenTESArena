#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "Game.h"
#include "GameState.h"
#include "SaveManager.h"
#include "../Assets/ArenaSave.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Audio/MusicLibrary.h"
#include "../Audio/MusicUtils.h"
#include "../Interface/GameWorldUiState.h"
#include "../Interface/LoadSaveUiMVC.h"
#include "../Items/ItemLibrary.h"
#include "../Player/Player.h"
#include "../Sky/SkyGeneration.h"
#include "../Sky/SkyUtils.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Stats/CharacterRaceLibrary.h"
#include "../Time/ArenaDateUtils.h"
#include "../Utilities/Platform.h"
#include "../World/MapDefinition.h"
#include "../World/MapType.h"
#include "../WorldMap/LocationDefinition.h"
#include "../WorldMap/ProvinceDefinition.h"
#include "../WorldMap/ProvinceLibrary.h"

#include "components/debug/Debug.h"
#include "components/utilities/File.h"
#include "components/utilities/Path.h"
#include "components/utilities/String.h"

namespace
{
	constexpr uint32_t SaveMagic = 0x4153544Fu; // "OTSA"
	constexpr uint32_t SaveVersion = 7;
	constexpr char SaveFilePrefix[] = "OTESA_SAVE.";

	bool WriteFileAtomically(const std::string &targetPath, const void *data, size_t size)
	{
		const std::string tmpPath = targetPath + ".tmp";
		{
			std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
			if (!ofs.is_open())
			{
				return false;
			}

			if (size > 0)
			{
				ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
			}
			ofs.flush();
			const bool writeGood = ofs.good();
			ofs.close();
			if (!writeGood || ofs.fail())
			{
				std::error_code removeEc;
				std::filesystem::remove(std::filesystem::path(tmpPath), removeEc);
				return false;
			}
		}

#ifdef _WIN32
		const std::wstring wTmp = std::filesystem::path(tmpPath).wstring();
		const std::wstring wDst = std::filesystem::path(targetPath).wstring();
		if (!MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		{
			std::error_code removeEc;
			std::filesystem::remove(std::filesystem::path(tmpPath), removeEc);
			return false;
		}
		return true;
#else
		std::error_code ec;
		std::filesystem::rename(std::filesystem::path(tmpPath), std::filesystem::path(targetPath), ec);
		if (ec)
		{
			std::error_code removeEc;
			std::filesystem::remove(std::filesystem::path(tmpPath), removeEc);
			return false;
		}
		return true;
#endif
	}

	bool IsValidItemType(ItemType type)
	{
		switch (type)
		{
		case ItemType::Accessory:
		case ItemType::Armor:
		case ItemType::Consumable:
		case ItemType::Gold:
		case ItemType::Misc:
		case ItemType::Shield:
		case ItemType::Trinket:
		case ItemType::Weapon:
			return true;
		default:
			return false;
		}
	}

	bool IsValidArmorMaterialType(ArenaArmorMaterialType mat)
	{
		return (mat == ArenaArmorMaterialType::Plate) ||
			(mat == ArenaArmorMaterialType::Chain) ||
			(mat == ArenaArmorMaterialType::Leather);
	}

	bool IsValidWeatherType(ArenaWeatherType weather)
	{
		const int v = static_cast<int>(weather);
		return (v >= static_cast<int>(ArenaWeatherType::Clear)) && (v <= static_cast<int>(ArenaWeatherType::SnowOvercast2));
	}

	bool SanitizeNonNegativeFinite(double &val)
	{
		if (!std::isfinite(val))
		{
			return false;
		}
		if (val < 0.0)
		{
			val = 0.0;
		}
		return true;
	}

	std::string MakeSlotFilePath(const std::string &savesDir, int slotIndex)
	{
		std::ostringstream oss;
		oss << savesDir << SaveFilePrefix << std::setw(2) << std::setfill('0') << slotIndex;
		return oss.str();
	}

	class BinaryWriter
	{
	private:
		std::vector<uint8_t> data;
	public:
		template<typename T>
		void writePod(const T &val)
		{
			const size_t prevSize = this->data.size();
			this->data.resize(prevSize + sizeof(T));
			std::memcpy(this->data.data() + prevSize, &val, sizeof(T));
		}

		void writeBool(bool val)
		{
			this->writePod<uint8_t>(val ? 1 : 0);
		}

		void writeInt32(int32_t val)
		{
			this->writePod<int32_t>(val);
		}

		void writeUInt32(uint32_t val)
		{
			this->writePod<uint32_t>(val);
		}

		void writeUInt16(uint16_t val)
		{
			this->writePod<uint16_t>(val);
		}

		void writeUInt8(uint8_t val)
		{
			this->writePod<uint8_t>(val);
		}

		void writeDouble(double val)
		{
			this->writePod<double>(val);
		}

		void writeString(const std::string &str)
		{
			const uint32_t len = static_cast<uint32_t>(str.size());
			this->writeUInt32(len);
			if (len > 0)
			{
				const size_t prevSize = this->data.size();
				this->data.resize(prevSize + len);
				std::memcpy(this->data.data() + prevSize, str.data(), len);
			}
		}

		void writeBytes(const void *ptr, size_t size)
		{
			if (size > 0)
			{
				const size_t prevSize = this->data.size();
				this->data.resize(prevSize + size);
				std::memcpy(this->data.data() + prevSize, ptr, size);
			}
		}

		const std::vector<uint8_t> &getData() const
		{
			return this->data;
		}
	};

	class BinaryReader
	{
	private:
		const uint8_t *ptr;
		size_t size;
		size_t offset;
		bool failed;
	public:
		BinaryReader(const uint8_t *ptr, size_t size)
			: ptr(ptr), size(size), offset(0), failed(false)
		{
		}

		bool ok() const
		{
			return !this->failed;
		}

		bool atEnd() const
		{
			return !this->failed && (this->offset == this->size);
		}

		void setFailed()
		{
			this->failed = true;
		}

		template<typename T>
		T readPod()
		{
			T val{};
			if (this->failed || (this->offset + sizeof(T) > this->size))
			{
				this->failed = true;
				return val;
			}

			std::memcpy(&val, this->ptr + this->offset, sizeof(T));
			this->offset += sizeof(T);
			return val;
		}

		bool readBool()
		{
			return this->readPod<uint8_t>() != 0;
		}

		int32_t readInt32()
		{
			return this->readPod<int32_t>();
		}

		uint32_t readUInt32()
		{
			return this->readPod<uint32_t>();
		}

		uint16_t readUInt16()
		{
			return this->readPod<uint16_t>();
		}

		uint8_t readUInt8()
		{
			return this->readPod<uint8_t>();
		}

		double readDouble()
		{
			return this->readPod<double>();
		}

		std::string readString()
		{
			const uint32_t len = this->readUInt32();
			if (this->failed || (len > (1024u * 1024u)) || (this->offset + len > this->size))
			{
				this->failed = true;
				return std::string();
			}

			std::string str(reinterpret_cast<const char*>(this->ptr + this->offset), len);
			this->offset += len;
			return str;
		}

		void readBytes(void *dst, size_t byteCount)
		{
			if (this->failed || (this->offset + byteCount > this->size))
			{
				this->failed = true;
				return;
			}

			if (byteCount > 0)
			{
				std::memcpy(dst, this->ptr + this->offset, byteCount);
				this->offset += byteCount;
			}
		}
	};

	void WriteWorldInt3(BinaryWriter &w, const WorldInt3 &v)
	{
		w.writeInt32(v.x);
		w.writeInt32(v.y);
		w.writeInt32(v.z);
	}

	WorldInt3 ReadWorldInt3(BinaryReader &r)
	{
		const int x = r.readInt32();
		const int y = r.readInt32();
		const int z = r.readInt32();
		return WorldInt3(x, y, z);
	}

	void WriteFixedChars(BinaryWriter &w, const char *buf, size_t size)
	{
		w.writeBytes(buf, size);
	}

	void ReadFixedChars(BinaryReader &r, char *buf, size_t size)
	{
		r.readBytes(buf, size);
		if (size > 0)
		{
			buf[size - 1] = '\0';
		}
	}

	void WriteItemDefinition(BinaryWriter &w, const ItemDefinition &def)
	{
		w.writeInt32(static_cast<int32_t>(def.type));
		w.writeBool(def.isStackable);
		w.writeBool(def.isEquippable);
		w.writeBool(def.isArtifact);
		if (def.isArtifact)
		{
			WriteFixedChars(w, def.artifact.flavorText, sizeof(def.artifact.flavorText));
			w.writeInt32(def.artifact.provinceCount);
			for (int i = 0; i < 8; i++)
			{
				w.writeInt32(def.artifact.provinceDefIDs[i]);
			}
		}

		switch (def.type)
		{
		case ItemType::Accessory:
			WriteFixedChars(w, def.accessory.name, sizeof(def.accessory.name));
			w.writeInt32(def.accessory.typeID);
			WriteFixedChars(w, def.accessory.unidentifiedName, sizeof(def.accessory.unidentifiedName));
			w.writeInt32(def.accessory.materialDefID);
			w.writeInt32(def.accessory.basePrice);
			w.writeInt32(def.accessory.attributeID);
			w.writeInt32(def.accessory.armorClass);
			break;
		case ItemType::Armor:
			WriteFixedChars(w, def.armor.name, sizeof(def.armor.name));
			w.writeInt32(def.armor.typeID);
			w.writeDouble(def.armor.weight);
			w.writeInt32(static_cast<int32_t>(def.armor.materialType));
			w.writeInt32(def.armor.armorClass);
			w.writeInt32(def.armor.basePrice);
			w.writeInt32(def.armor.plateMaterialDefID);
			w.writeUInt16(def.armor.conditionCode);
			w.writeInt32(def.armor.enchantAttribute);
			w.writeInt32(def.armor.enchantSpell);
			break;
		case ItemType::Consumable:
			WriteFixedChars(w, def.consumable.name, sizeof(def.consumable.name));
			w.writeInt32(def.consumable.typeID);
			w.writeInt32(def.consumable.basePrice);
			WriteFixedChars(w, def.consumable.unidentifiedName, sizeof(def.consumable.unidentifiedName));
			w.writeInt32(def.consumable.spellID);
			break;
		case ItemType::Gold:
			WriteFixedChars(w, def.gold.nameSingular, sizeof(def.gold.nameSingular));
			WriteFixedChars(w, def.gold.namePlural, sizeof(def.gold.namePlural));
			break;
		case ItemType::Misc:
			WriteFixedChars(w, def.misc.name, sizeof(def.misc.name));
			w.writeInt32(def.misc.typeID);
			break;
		case ItemType::Shield:
			WriteFixedChars(w, def.shield.name, sizeof(def.shield.name));
			w.writeInt32(def.shield.armorTypeID);
			w.writeDouble(def.shield.weight);
			w.writeInt32(def.shield.armorClass);
			w.writeInt32(def.shield.basePrice);
			w.writeUInt16(def.shield.conditionCode);
			w.writeInt32(def.shield.enchantAttribute);
			w.writeInt32(def.shield.enchantSpell);
			w.writeInt32(def.shield.materialIndex);
			break;
		case ItemType::Trinket:
			WriteFixedChars(w, def.trinket.name, sizeof(def.trinket.name));
			w.writeInt32(def.trinket.typeID);
			w.writeInt32(def.trinket.basePrice);
			WriteFixedChars(w, def.trinket.unidentifiedName, sizeof(def.trinket.unidentifiedName));
			w.writeInt32(def.trinket.spellID);
			w.writeInt32(def.trinket.charges);
			break;
		case ItemType::Weapon:
			WriteFixedChars(w, def.weapon.name, sizeof(def.weapon.name));
			w.writeInt32(def.weapon.typeID);
			w.writeDouble(def.weapon.weight);
			w.writeInt32(def.weapon.basePrice);
			w.writeInt32(def.weapon.damageMin);
			w.writeInt32(def.weapon.damageMax);
			w.writeInt32(def.weapon.handCount);
			w.writeBool(def.weapon.isRanged);
			w.writeInt32(def.weapon.materialDefID);
			w.writeInt32(def.weapon.weaponAnimDefID);
			w.writeUInt16(def.weapon.conditionCode);
			w.writeInt32(def.weapon.enchantAttribute);
			w.writeInt32(def.weapon.enchantSpell);
			break;
		}
	}

	ItemDefinition ReadItemDefinition(BinaryReader &r)
	{
		ItemDefinition def;
		const ItemType type = static_cast<ItemType>(r.readInt32());
		if (!IsValidItemType(type))
		{
			r.setFailed();
			return def;
		}

		def.init(type);
		def.isStackable = r.readBool();
		def.isEquippable = r.readBool();
		def.isArtifact = r.readBool();
		if (def.isArtifact)
		{
			ReadFixedChars(r, def.artifact.flavorText, sizeof(def.artifact.flavorText));
			def.artifact.provinceCount = r.readInt32();
			if ((def.artifact.provinceCount < 0) || (def.artifact.provinceCount > 8))
			{
				r.setFailed();
				def.artifact.provinceCount = std::clamp(def.artifact.provinceCount, 0, 8);
			}
			for (int i = 0; i < 8; i++)
			{
				def.artifact.provinceDefIDs[i] = r.readInt32();
			}
		}

		switch (type)
		{
		case ItemType::Accessory:
			ReadFixedChars(r, def.accessory.name, sizeof(def.accessory.name));
			def.accessory.typeID = r.readInt32();
			ReadFixedChars(r, def.accessory.unidentifiedName, sizeof(def.accessory.unidentifiedName));
			def.accessory.materialDefID = r.readInt32();
			def.accessory.basePrice = r.readInt32();
			def.accessory.attributeID = r.readInt32();
			def.accessory.armorClass = r.readInt32();
			break;
		case ItemType::Armor:
			ReadFixedChars(r, def.armor.name, sizeof(def.armor.name));
			def.armor.typeID = r.readInt32();
			def.armor.weight = r.readDouble();
			if (!SanitizeNonNegativeFinite(def.armor.weight)) { r.setFailed(); }
			def.armor.materialType = static_cast<ArenaArmorMaterialType>(r.readInt32());
			if (!IsValidArmorMaterialType(def.armor.materialType)) { r.setFailed(); }
			def.armor.armorClass = r.readInt32();
			def.armor.basePrice = r.readInt32();
			def.armor.plateMaterialDefID = r.readInt32();
			def.armor.conditionCode = r.readUInt16();
			def.armor.enchantAttribute = r.readInt32();
			def.armor.enchantSpell = r.readInt32();
			break;
		case ItemType::Consumable:
			ReadFixedChars(r, def.consumable.name, sizeof(def.consumable.name));
			def.consumable.typeID = r.readInt32();
			def.consumable.basePrice = r.readInt32();
			ReadFixedChars(r, def.consumable.unidentifiedName, sizeof(def.consumable.unidentifiedName));
			def.consumable.spellID = r.readInt32();
			break;
		case ItemType::Gold:
			ReadFixedChars(r, def.gold.nameSingular, sizeof(def.gold.nameSingular));
			ReadFixedChars(r, def.gold.namePlural, sizeof(def.gold.namePlural));
			break;
		case ItemType::Misc:
			ReadFixedChars(r, def.misc.name, sizeof(def.misc.name));
			def.misc.typeID = r.readInt32();
			break;
		case ItemType::Shield:
			ReadFixedChars(r, def.shield.name, sizeof(def.shield.name));
			def.shield.armorTypeID = r.readInt32();
			def.shield.weight = r.readDouble();
			if (!SanitizeNonNegativeFinite(def.shield.weight)) { r.setFailed(); }
			def.shield.armorClass = r.readInt32();
			def.shield.basePrice = r.readInt32();
			def.shield.conditionCode = r.readUInt16();
			def.shield.enchantAttribute = r.readInt32();
			def.shield.enchantSpell = r.readInt32();
			def.shield.materialIndex = r.readInt32();
			break;
		case ItemType::Trinket:
			ReadFixedChars(r, def.trinket.name, sizeof(def.trinket.name));
			def.trinket.typeID = r.readInt32();
			def.trinket.basePrice = r.readInt32();
			ReadFixedChars(r, def.trinket.unidentifiedName, sizeof(def.trinket.unidentifiedName));
			def.trinket.spellID = r.readInt32();
			def.trinket.charges = r.readInt32();
			break;
		case ItemType::Weapon:
			ReadFixedChars(r, def.weapon.name, sizeof(def.weapon.name));
			def.weapon.typeID = r.readInt32();
			def.weapon.weight = r.readDouble();
			if (!SanitizeNonNegativeFinite(def.weapon.weight)) { r.setFailed(); }
			def.weapon.basePrice = r.readInt32();
			def.weapon.damageMin = r.readInt32();
			def.weapon.damageMax = r.readInt32();
			def.weapon.handCount = r.readInt32();
			def.weapon.isRanged = r.readBool();
			def.weapon.materialDefID = r.readInt32();
			def.weapon.weaponAnimDefID = r.readInt32();
			def.weapon.conditionCode = r.readUInt16();
			def.weapon.enchantAttribute = r.readInt32();
			def.weapon.enchantSpell = r.readInt32();
			break;
		}
		return def;
	}

	struct ParsedItemInstance
	{
		ItemInstance item;
		bool hasCustomDef = false;
		ItemDefinition customDef;
	};

	void WriteItemInstance(BinaryWriter &w, const ItemInstance &item)
	{
		w.writeInt32(item.defID);
		w.writeInt32(item.stackAmount);
		w.writeBool(item.isEquipped);
		w.writeBool(item.identified);
		w.writeUInt16(item.condition);
		w.writeUInt16(item.maxCondition);
		w.writeInt32(item.enchantmentBonusApplied);
		w.writeInt32(item.charges);

		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		const bool hasCustomDef = item.isValid() && (item.defID >= itemLibrary.getBaseCount()) && (item.defID < itemLibrary.getCount());
		w.writeBool(hasCustomDef);
		if (hasCustomDef)
		{
			WriteItemDefinition(w, itemLibrary.getDefinition(item.defID));
		}
	}

	ParsedItemInstance ReadParsedItemInstance(BinaryReader &r, uint32_t saveVersion)
	{
		ParsedItemInstance parsed;
		parsed.item.defID = r.readInt32();
		parsed.item.stackAmount = r.readInt32();
		parsed.item.isEquipped = r.readBool();
		parsed.item.identified = r.readBool();
		parsed.item.condition = r.readUInt16();
		parsed.item.maxCondition = r.readUInt16();
		parsed.item.enchantmentBonusApplied = r.readInt32();
		parsed.item.charges = r.readInt32();

		if (saveVersion >= 2)
		{
			parsed.hasCustomDef = r.readBool();
			if (parsed.hasCustomDef)
			{
				parsed.customDef = ReadItemDefinition(r);
			}
		}

		return parsed;
	}

	ItemInstance ResolveParsedItemInstance(const ParsedItemInstance &parsed, ItemLibrary &itemLibrary)
	{
		ItemInstance item = parsed.item;
		if (parsed.hasCustomDef)
		{
			item.defID = itemLibrary.findOrAddDefinition(parsed.customDef);
		}

		if (item.isValid() && ((item.defID < 0) || (item.defID >= itemLibrary.getCount()) || (item.stackAmount <= 0)))
		{
			DebugLogWarningFormat("SaveManager: skipping invalid ItemDefinitionID %d (library count %d).", item.defID, itemLibrary.getCount());
			item.clear();
		}

		return item;
	}

	void WriteSpellData(BinaryWriter &w, const ArenaTypes::SpellData &s)
	{
		for (int i = 0; i < 6; i++)
		{
			for (int j = 0; j < 3; j++)
			{
				w.writeUInt16(s.params[i][j]);
			}
		}
		w.writeUInt8(s.targetType);
		w.writeUInt8(s.unknown);
		w.writeUInt8(s.element);
		w.writeUInt16(s.flags);
		for (int i = 0; i < 3; i++) { w.writeUInt8(s.effects[i]); }
		for (int i = 0; i < 3; i++) { w.writeUInt8(s.subEffects[i]); }
		for (int i = 0; i < 3; i++) { w.writeUInt8(s.affectedAttributes[i]); }
		w.writeUInt16(s.cost);
		w.writeBytes(s.name.data(), s.name.size());
	}

	ArenaTypes::SpellData ReadSpellData(BinaryReader &r)
	{
		ArenaTypes::SpellData s{};
		for (int i = 0; i < 6; i++)
		{
			for (int j = 0; j < 3; j++)
			{
				s.params[i][j] = r.readUInt16();
			}
		}
		s.targetType = r.readUInt8();
		s.unknown = r.readUInt8();
		s.element = r.readUInt8();
		s.flags = r.readUInt16();
		for (int i = 0; i < 3; i++) { s.effects[i] = r.readUInt8(); }
		for (int i = 0; i < 3; i++) { s.subEffects[i] = r.readUInt8(); }
		for (int i = 0; i < 3; i++) { s.affectedAttributes[i] = r.readUInt8(); }
		s.cost = r.readUInt16();
		r.readBytes(s.name.data(), s.name.size());
		s.name.back() = '\0';
		return s;
	}

	void WriteQuestRecord(BinaryWriter &w, const QuestRecord &q)
	{
		w.writeInt32(q.kind);
		w.writeInt32(q.stage);
		w.writeBool(q.errand);
		w.writeInt32(q.goalKind);
		w.writeUInt32(q.madeSeed);
		w.writeInt32(q.amount);
		w.writeInt32(q.detail);
		w.writeUInt32(q.startedAtMinute);
		w.writeUInt32(q.deadlineMinute);
		w.writeInt32(q.giverX);
		w.writeInt32(q.giverZ);
		w.writeInt32(q.goalX);
		w.writeInt32(q.goalZ);
		w.writeInt32(q.giverDoor);
		w.writeInt32(q.goalDoor);
		w.writeBool(q.goalReached);
		w.writeBool(q.warned);
		w.writeInt32(q.originProvinceDefID);
		w.writeInt32(q.originLocationIndex);
		w.writeInt32(q.targetProvinceDefID);
		w.writeInt32(q.targetLocationIndex);
		w.writeUInt32(q.rewardGold);
		w.writeUInt32(q.nameSeed);
		w.writeInt32(q.creature);
		w.writeInt32(q.placeType);
		w.writeInt32(q.dungeonNameIndex);
		w.writeInt32(q.ambushRow);
		w.writeString(q.goalName);
	}

	void ReadQuestRecord(BinaryReader &r, QuestRecord &q, uint32_t version)
	{
		q.clear();
		q.kind = r.readInt32();
		q.stage = r.readInt32();
		q.errand = r.readBool();
		q.goalKind = r.readInt32();
		q.madeSeed = r.readUInt32();
		q.amount = r.readInt32();
		q.detail = r.readInt32();
		q.startedAtMinute = r.readUInt32();
		q.deadlineMinute = r.readUInt32();
		q.giverX = r.readInt32();
		q.giverZ = r.readInt32();
		q.goalX = r.readInt32();
		q.goalZ = r.readInt32();
		q.giverDoor = r.readInt32();
		q.goalDoor = r.readInt32();
		q.goalReached = r.readBool();
		q.warned = r.readBool();
		q.originProvinceDefID = r.readInt32();
		q.originLocationIndex = r.readInt32();
		q.targetProvinceDefID = r.readInt32();
		q.targetLocationIndex = r.readInt32();
		q.rewardGold = r.readUInt32();
		q.nameSeed = r.readUInt32();
		q.creature = r.readInt32();
		q.placeType = r.readInt32();
		q.dungeonNameIndex = r.readInt32();
		q.ambushRow = r.readInt32();
		if (version >= 5)
		{
			q.goalName = r.readString();
		}
	}

	void WriteEffectsState(BinaryWriter &w, const PlayerEffectsState &e)
	{
		w.writeInt32(e.diseaseID);
		w.writeDouble(e.diseaseSecondsRemaining);
		w.writeDouble(e.paralysisSecondsRemaining);
		w.writeDouble(e.drunkPercent);
		w.writeDouble(e.poisonSecondsRemaining);
		w.writeDouble(e.poisonTickSeconds);
		w.writeInt32(e.poisonDamagePerSecond);
		w.writeInt32(e.spellAbsorb);
		for (int i = 0; i < 5; i++)
		{
			w.writeInt32(e.resistPercent[i]);
			w.writeDouble(e.resistSeconds[i]);
		}
		w.writeDouble(e.invisibleSeconds);
		w.writeDouble(e.invisibilityBreakSeconds);
		w.writeDouble(e.sanctuarySeconds);
		w.writeDouble(e.silenceSeconds);
		w.writeDouble(e.levitateSeconds);
		w.writeDouble(e.lightSeconds);
		w.writeInt32(e.lightStrength);
		w.writeDouble(e.spellAbsorbSeconds);
		w.writeInt32(e.spellAbsorbPercent);
		w.writeDouble(e.reflectSeconds);
		w.writeInt32(e.reflectPercent);
		w.writeDouble(e.resistSpellSeconds);
		w.writeInt32(e.resistSpellPercent);
		for (int i = 0; i < PrimaryAttributes::COUNT; i++)
		{
			w.writeInt32(e.attributeBonus[i]);
			w.writeDouble(e.attributeSeconds[i]);
		}
		w.writeInt32(e.openSpellPower);
		w.writeInt32(e.openSpellLevel);
		w.writeInt32(e.lockSpellLevel);
		w.writeInt32(e.wallSpellCharges);
		w.writeInt32(e.floorSpellCharges);
		w.writeInt32(e.regenAmount);
		w.writeDouble(e.regenPeriodSeconds);
		w.writeDouble(e.regenSecondsRemaining);
		w.writeDouble(e.regenTickSeconds);
		// SaveVersion >= 3: curse + equipped gear attribute bonuses.
		w.writeDouble(e.curseSecondsRemaining);
		w.writeInt32(e.cursePenalty);
		for (int i = 0; i < PrimaryAttributes::COUNT; i++)
		{
			w.writeInt32(e.gearAttributeBonus[i]);
		}
		// SaveVersion >= 4: disease drain progress & penalties.
		w.writeDouble(e.diseaseTickSeconds);
		for (int i = 0; i < PrimaryAttributes::COUNT; i++)
		{
			w.writeInt32(e.diseaseAttributePenalty[i]);
		}
		// SaveVersion >= 7: tavern drinks consumed counter.
		w.writeInt32(e.drinksConsumed);
	}

	void ReadEffectsState(BinaryReader &r, PlayerEffectsState &e, uint32_t version)
	{
		e.clear();
		e.diseaseID = r.readInt32();
		e.diseaseSecondsRemaining = r.readDouble();
		e.paralysisSecondsRemaining = r.readDouble();
		e.drunkPercent = r.readDouble();
		e.poisonSecondsRemaining = r.readDouble();
		e.poisonTickSeconds = r.readDouble();
		e.poisonDamagePerSecond = r.readInt32();
		e.spellAbsorb = r.readInt32();
		for (int i = 0; i < 5; i++)
		{
			e.resistPercent[i] = r.readInt32();
			e.resistSeconds[i] = r.readDouble();
		}
		e.invisibleSeconds = r.readDouble();
		e.invisibilityBreakSeconds = r.readDouble();
		e.sanctuarySeconds = r.readDouble();
		e.silenceSeconds = r.readDouble();
		e.levitateSeconds = r.readDouble();
		e.lightSeconds = r.readDouble();
		e.lightStrength = r.readInt32();
		e.spellAbsorbSeconds = r.readDouble();
		e.spellAbsorbPercent = r.readInt32();
		e.reflectSeconds = r.readDouble();
		e.reflectPercent = r.readInt32();
		e.resistSpellSeconds = r.readDouble();
		e.resistSpellPercent = r.readInt32();
		for (int i = 0; i < PrimaryAttributes::COUNT; i++)
		{
			e.attributeBonus[i] = r.readInt32();
			e.attributeSeconds[i] = r.readDouble();
		}
		e.openSpellPower = r.readInt32();
		e.openSpellLevel = r.readInt32();
		e.lockSpellLevel = r.readInt32();
		e.wallSpellCharges = r.readInt32();
		e.floorSpellCharges = r.readInt32();
		e.regenAmount = r.readInt32();
		e.regenPeriodSeconds = r.readDouble();
		e.regenSecondsRemaining = r.readDouble();
		e.regenTickSeconds = r.readDouble();
		if (version >= 3)
		{
			e.curseSecondsRemaining = r.readDouble();
			e.cursePenalty = r.readInt32();
			for (int i = 0; i < PrimaryAttributes::COUNT; i++)
			{
				e.gearAttributeBonus[i] = r.readInt32();
			}
		}
		if (version >= 4)
		{
			e.diseaseTickSeconds = r.readDouble();
			for (int i = 0; i < PrimaryAttributes::COUNT; i++)
			{
				e.diseaseAttributePenalty[i] = r.readInt32();
			}
		}
		if (version >= 7)
		{
			e.drinksConsumed = std::max(0, r.readInt32());
		}

		bool timersOk =
			SanitizeNonNegativeFinite(e.diseaseSecondsRemaining) &&
			SanitizeNonNegativeFinite(e.diseaseTickSeconds) &&
			SanitizeNonNegativeFinite(e.paralysisSecondsRemaining) &&
			SanitizeNonNegativeFinite(e.drunkPercent) &&
			SanitizeNonNegativeFinite(e.poisonSecondsRemaining) &&
			SanitizeNonNegativeFinite(e.poisonTickSeconds) &&
			SanitizeNonNegativeFinite(e.curseSecondsRemaining) &&
			SanitizeNonNegativeFinite(e.invisibleSeconds) &&
			SanitizeNonNegativeFinite(e.invisibilityBreakSeconds) &&
			SanitizeNonNegativeFinite(e.sanctuarySeconds) &&
			SanitizeNonNegativeFinite(e.silenceSeconds) &&
			SanitizeNonNegativeFinite(e.levitateSeconds) &&
			SanitizeNonNegativeFinite(e.lightSeconds) &&
			SanitizeNonNegativeFinite(e.spellAbsorbSeconds) &&
			SanitizeNonNegativeFinite(e.reflectSeconds) &&
			SanitizeNonNegativeFinite(e.resistSpellSeconds) &&
			SanitizeNonNegativeFinite(e.regenPeriodSeconds) &&
			SanitizeNonNegativeFinite(e.regenSecondsRemaining) &&
			SanitizeNonNegativeFinite(e.regenTickSeconds);
		for (int i = 0; i < 5; i++)
		{
			timersOk = timersOk && SanitizeNonNegativeFinite(e.resistSeconds[i]);
			e.resistPercent[i] = std::clamp(e.resistPercent[i], 0, 100);
		}
		for (int i = 0; i < PrimaryAttributes::COUNT; i++)
		{
			timersOk = timersOk && SanitizeNonNegativeFinite(e.attributeSeconds[i]);
		}
		if (!timersOk)
		{
			r.setFailed();
		}
		if ((e.regenSecondsRemaining > 0.0) && (e.regenPeriodSeconds <= 0.0))
		{
			e.regenPeriodSeconds = 1.0;
		}
		e.spellAbsorb = std::max(0, e.spellAbsorb);
		e.lightStrength = std::clamp(e.lightStrength, 0, 32);
	}

	void WriteWeatherDef(BinaryWriter &w, const WeatherDefinition &wd)
	{
		w.writeInt32(static_cast<int32_t>(wd.type));
		if (wd.type == WeatherType::Overcast)
		{
			w.writeBool(wd.overcast.heavyFog);
		}
		else if (wd.type == WeatherType::Rain)
		{
			w.writeBool(wd.rain.thunderstorm);
		}
		else if (wd.type == WeatherType::Snow)
		{
			w.writeBool(wd.snow.overcast);
			w.writeBool(wd.snow.heavyFog);
		}
	}

	WeatherDefinition ReadWeatherDef(BinaryReader &r)
	{
		WeatherDefinition wd;
		const WeatherType type = static_cast<WeatherType>(r.readInt32());
		if (type == WeatherType::Overcast)
		{
			wd.initOvercast(r.readBool());
		}
		else if (type == WeatherType::Rain)
		{
			wd.initRain(r.readBool());
		}
		else if (type == WeatherType::Snow)
		{
			const bool overcast = r.readBool();
			const bool heavyFog = r.readBool();
			wd.initSnow(overcast, heavyFog);
		}
		else
		{
			wd.initClear();
		}
		return wd;
	}

	bool WriteNamesDat(const std::string &savesDir, int slotIndex, const std::string &slotName)
	{
		std::array<uint8_t, ArenaTypes::Names::SIZE> raw{};
		const std::string namesPath = savesDir + LoadSaveUiModel::ArenaSaveNamesFilename;
		if (File::exists(namesPath.c_str()))
		{
			std::ifstream ifs(namesPath, std::ios::binary);
			if (ifs.is_open())
			{
				ifs.read(reinterpret_cast<char*>(raw.data()), raw.size());
			}
		}

		const size_t entryOffset = static_cast<size_t>(slotIndex) * ArenaTypes::Names::Entry::SIZE;
		std::memset(raw.data() + entryOffset, 0, ArenaTypes::Names::Entry::SIZE);
		const size_t copyLen = std::min(slotName.size(), static_cast<size_t>(SaveManager::MaxSlotNameLength));
		if (copyLen > 0)
		{
			std::memcpy(raw.data() + entryOffset, slotName.data(), copyLen);
		}

		return WriteFileAtomically(namesPath, raw.data(), raw.size());
	}

	std::string ReadFallbackDisplayNameFromSlotFile(const std::string &slotPath)
	{
		std::ifstream ifs(slotPath, std::ios::binary);
		if (!ifs.is_open())
		{
			return std::string();
		}

		uint8_t header[128]{};
		ifs.read(reinterpret_cast<char*>(header), sizeof(header));
		const size_t bytesRead = static_cast<size_t>(ifs.gcount());
		if (bytesRead < 12)
		{
			return std::string();
		}

		BinaryReader r(header, bytesRead);
		const uint32_t magic = r.readUInt32();
		const uint32_t version = r.readUInt32();
		if (!r.ok() || (magic != SaveMagic) || (version == 0) || (version > SaveVersion))
		{
			return std::string();
		}

		std::string name = r.readString();
		if (!r.ok() || name.empty())
		{
			return std::string();
		}
		if (name.size() > static_cast<size_t>(SaveManager::MaxSlotNameLength))
		{
			name.resize(SaveManager::MaxSlotNameLength);
		}
		return name;
	}
}

bool SaveManager::canSaveHere(const Game &game)
{
	const GameState &gameState = game.gameState;
	if (!gameState.isActiveMapValid() || gameState.hasPendingSceneChange())
	{
		return false;
	}

	if (game.player.currentHealth <= 0.0)
	{
		return false;
	}

	// Disallow saving while occupying a boat so reloads never drop the player into deep water without their boat.
	if (game.player.vehicleState.isInVehicle())
	{
		return false;
	}

	// 25FD:0002: refused in a tavern (4), temple (5), or store (6).
	if (gameState.getActiveMapType() == MapType::Interior)
	{
		const ArenaInteriorType interiorType = gameState.getActiveMapDef().getSubDefinition().interior.interiorType;
		if ((interiorType == ArenaInteriorType::Tavern) ||
			(interiorType == ArenaInteriorType::Temple) ||
			(interiorType == ArenaInteriorType::Equipment))
		{
			return false;
		}
	}

	return true;
}

std::string SaveManager::getSavesDirectory(const Game &game)
{
	const std::string &arenaSavesPath = game.options.getMisc_ArenaSavesPath();
	const bool savesPathIsRelative = Path::isRelative(arenaSavesPath.c_str());
	const std::string path = (savesPathIsRelative ? Platform::getBasePath() : "") + arenaSavesPath;
	return String::addTrailingSlashIfMissing(path);
}

std::vector<std::string> SaveManager::readSlotNames(const Game &game)
{
	std::vector<std::string> result(SaveManager::SlotCount);
	const std::string savesDir = SaveManager::getSavesDirectory(game);
	const std::string namesPath = savesDir + LoadSaveUiModel::ArenaSaveNamesFilename;

	std::unique_ptr<ArenaTypes::Names> names;
	if (File::exists(namesPath.c_str()))
	{
		names = ArenaSave::loadNAMES(savesDir);
	}

	for (int i = 0; i < SaveManager::SlotCount; i++)
	{
		const std::string slotPath = MakeSlotFilePath(savesDir, i);
		if (!File::exists(slotPath.c_str()))
		{
			// Do not expose stale or classic DOS NAMES.DAT labels for slots that lack an OTESA_SAVE.0x file.
			continue;
		}

		if (names != nullptr)
		{
			const ArenaTypes::Names::Entry &entry = names->entries[i];
			const size_t maxLen = entry.name.size();
			const char *begin = entry.name.data();
			size_t len = 0;
			while ((len < maxLen) && (begin[len] != '\0'))
			{
				len++;
			}
			result[i].assign(begin, len);
		}

		// If NAMES.DAT is missing or blank for an existing save file, recover a visible fallback label.
		const bool isBlank = std::all_of(result[i].begin(), result[i].end(),
			[](unsigned char c) { return (c == ' ') || (c == '\t'); });
		if (result[i].empty() || isBlank)
		{
			const std::string headerName = ReadFallbackDisplayNameFromSlotFile(slotPath);
			result[i] = !headerName.empty() ? headerName : String::format("Save %d", i);
		}
	}

	return result;
}

bool SaveManager::hasSaveSlot(const Game &game, int slotIndex)
{
	if ((slotIndex < 0) || (slotIndex >= SaveManager::SlotCount))
	{
		return false;
	}

	const std::string savesDir = SaveManager::getSavesDirectory(game);
	const std::string filePath = MakeSlotFilePath(savesDir, slotIndex);
	return File::exists(filePath.c_str());
}

bool SaveManager::saveSlot(Game &game, int slotIndex, const std::string &slotName, std::string *outError)
{
	if ((slotIndex < 0) || (slotIndex >= SaveManager::SlotCount))
	{
		if (outError != nullptr) { *outError = "Invalid save slot."; }
		return false;
	}

	const GameState &gameState = game.gameState;
	if (!gameState.isActiveMapValid())
	{
		if (outError != nullptr) { *outError = "No active game to save."; }
		return false;
	}

	if (!SaveManager::canSaveHere(game))
	{
		if (outError != nullptr) { *outError = "You cannot save here."; }
		return false;
	}

	const std::string savesDir = SaveManager::getSavesDirectory(game);
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::path(savesDir), ec);
	if (ec)
	{
		if (outError != nullptr) { *outError = "Could not create saves directory."; }
		return false;
	}

	BinaryWriter w;
	w.writeUInt32(SaveMagic);
	w.writeUInt32(SaveVersion);

	// 1. Player
	const Player &p = game.player;
	w.writeString(p.displayName);
	w.writeString(p.firstName);
	w.writeBool(p.male);
	w.writeInt32(p.raceDefID);
	w.writeInt32(p.charClassDefID);
	w.writeInt32(p.portraitID);

	const WorldDouble3 feetPos = p.getFeetPosition();
	w.writeDouble(feetPos.x);
	w.writeDouble(feetPos.y);
	w.writeDouble(feetPos.z);
	w.writeDouble(p.angleX);
	w.writeDouble(p.angleY);

	w.writeDouble(p.maxHealth);
	w.writeDouble(p.currentHealth);
	w.writeDouble(p.maxStamina);
	w.writeDouble(p.currentStamina);
	w.writeDouble(p.maxSpellPoints);
	w.writeDouble(p.currentSpellPoints);
	w.writeInt32(p.level);
	w.writeInt32(p.experience);
	w.writeInt32(p.gold);

	const Span<const PrimaryAttribute> attrView = p.primaryAttributes.getView();
	for (int i = 0; i < PrimaryAttributes::COUNT; i++)
	{
		w.writeInt32(attrView[i].maxValue);
	}

	WriteEffectsState(w, p.effectsState);

	for (int i = 0; i < ArenaItemUtils::DoorKeyCount; i++)
	{
		w.writeInt32(p.keyInventory[i]);
	}

	std::vector<ItemInstance> validItems;
	int remappedSelectedPotionSlot = -1;
	for (int i = 0; i < p.inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &slot = p.inventory.getSlot(i);
		if (slot.isValid())
		{
			if (i == p.selectedPotionSlot)
			{
				remappedSelectedPotionSlot = static_cast<int>(validItems.size());
			}
			validItems.emplace_back(slot);
		}
	}
	w.writeUInt32(static_cast<uint32_t>(validItems.size()));
	for (const ItemInstance &item : validItems)
	{
		WriteItemInstance(w, item);
	}

	for (int i = 0; i < Player::StandardSpellCount; i++)
	{
		w.writeBool(p.knownSpells[i]);
		w.writeBool(p.standardSpellRenamed[i]);
		w.writeBytes(p.standardSpellNames[i], sizeof(p.standardSpellNames[i]));
	}
	for (int i = 0; i < Player::CustomSpellCount; i++)
	{
		w.writeBool(p.customSpellKnown[i]);
		WriteSpellData(w, p.customSpells[i]);
	}
	w.writeInt32(p.selectedSpellIndex);
	w.writeInt32(remappedSelectedPotionSlot);

	for (int i = 0; i < Player::RepairJobCount; i++)
	{
		w.writeBool(p.repairJobs[i].taken);
		w.writeUInt32(p.repairJobs[i].readyAtMinute);
		WriteItemInstance(w, p.repairJobs[i].item);
	}

	w.writeInt32(p.blessing);
	w.writeUInt32(p.blessingWeek);
	w.writeInt32(p.lastDonation);
	w.writeUInt32(p.donatedAtMinute);

	// Staff & Artifact
	w.writeInt32(p.staffPieces);
	w.writeBool(p.staffDreamPending);
	w.writeBool(p.staffSpoken);
	w.writeBool(p.staffAgreed);
	w.writeBool(p.staffParchment);
	w.writeBool(p.staffPieceMarked);
	w.writeBool(p.staffReady);
	w.writeBool(p.staffEndingSeen);

	w.writeInt32(p.artifactStep);
	w.writeUInt16(p.artifactDone);
	w.writeBool(p.artifactOffered);
	w.writeBool(p.artifactInformantTold);
	w.writeInt32(p.artifactMapLocation);
	w.writeUInt32(p.artifactNameSeed);
	w.writeUInt32(p.artifactInformantStartMinute);
	w.writeInt32(p.artifactInformantDays);
	w.writeInt32(p.artifactInformantPrice);
	w.writeInt32(p.artifactInformantProvinceDefID);
	w.writeInt32(p.artifactInformantLocationIndex);
	w.writeUInt16(p.artifactInformantDoorOffset);
	w.writeString(p.artifactInformantTavernName);
	w.writeBool(p.artifactInformantMet);
	w.writeBool(p.artifactInformantPriceNamed);
	w.writeString(p.artifactMapDungeonName);
	w.writeString(p.artifactNextDungeonName);
	w.writeInt32(p.artifactNextProvince);
	w.writeInt32(p.artifactNextLocation);
	w.writeBool(p.artifactHeld);
	w.writeInt32(p.artifactHeldStep);
	w.writeInt32(p.artifactCondition);
	w.writeInt32(p.artifactCharmDay);
	w.writeInt32(p.ambushOpponentSpawnID);
	w.writeInt32(p.ambushFactionRow);

	// QuestBoard
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		WriteQuestRecord(w, p.quests.errands[i]);
	}
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		WriteQuestRecord(w, p.quests.provinceQuests[i]);
	}
	for (int i = 0; i < QuestBoard::FailureCount; i++)
	{
		w.writeInt32(p.quests.failures[i].stage);
		w.writeInt32(p.quests.failures[i].locationIndex);
		w.writeUInt32(p.quests.failures[i].forgetAt);
	}
	w.writeUInt32(static_cast<uint32_t>(p.quests.logLines.size()));
	for (const std::string &line : p.quests.logLines)
	{
		w.writeString(line);
	}
	w.writeInt32(p.quests.seenProvinceDefID);
	w.writeInt32(p.quests.seenLocationIndex);
	w.writeInt32(p.quests.ambushCountdown);

	// 2. GameState time, weather, location, rented room
	w.writeInt32(gameState.date.getYear());
	w.writeInt32(gameState.date.getMonth());
	w.writeInt32(gameState.date.getDay());
	w.writeInt32(gameState.clock.hours);
	w.writeInt32(gameState.clock.minutes);
	w.writeInt32(gameState.clock.seconds);
	w.writeDouble(gameState.clock.fractionalSecond);

	for (int i = 0; i < GameState::WORLD_MAP_WEATHER_QUADRANT_COUNT; i++)
	{
		w.writeInt32(static_cast<int32_t>(gameState.worldMapWeathers[i]));
	}
	WriteWeatherDef(w, gameState.weatherDef);

	w.writeInt32(gameState.tavernRentedRoomState.roomType);
	w.writeDouble(gameState.tavernRentedRoomState.remainingSeconds);
	w.writeInt32(gameState.tavernRentedRoomState.provinceDefID);
	w.writeInt32(gameState.tavernRentedRoomState.locationIndex);
	w.writeInt32(gameState.tavernRentedRoomState.doorVoxelOffset);

	w.writeInt32(gameState.provinceDefID);
	w.writeInt32(gameState.locationIndex);
	w.writeInt32(gameState.activeLevelIndex);

	const MapType activeMapType = gameState.activeMapDef.getMapType();
	w.writeInt32(static_cast<int32_t>(activeMapType));

	if (activeMapType == MapType::Interior)
	{
		const MapDefinitionInterior &interiorDef = gameState.activeMapDef.getSubDefinition().interior;
		const MapGenerationInteriorInfo &genInfo = interiorDef.savedGenInfo;
		w.writeInt32(static_cast<int32_t>(genInfo.type));
		w.writeInt32(static_cast<int32_t>(genInfo.interiorType));
		if (genInfo.type == MapGenerationInteriorType::Prefab)
		{
			w.writeString(genInfo.prefab.mifName);
			w.writeInt32(static_cast<int32_t>(genInfo.prefab.interiorType));
			w.writeBool(genInfo.prefab.rulerIsMale.has_value());
			w.writeBool(genInfo.prefab.rulerIsMale.value_or(true));
			w.writeString(genInfo.prefab.displayName);
			w.writeBool(genInfo.prefab.doorVoxelOffset.has_value());
			w.writeUInt16(genInfo.prefab.doorVoxelOffset.value_or(0));
		}
		else
		{
			w.writeUInt32(genInfo.dungeon.dungeonDef.dungeonSeed);
			w.writeInt32(genInfo.dungeon.dungeonDef.widthChunkCount);
			w.writeInt32(genInfo.dungeon.dungeonDef.heightChunkCount);
			w.writeBool(genInfo.dungeon.isArtifactDungeon);
		}
	}

	const bool hasPrevReturn = gameState.prevMapSavedGenInfo.isValid() && gameState.prevMapReturnCoord.has_value();
	w.writeBool(hasPrevReturn);
	if (hasPrevReturn)
	{
		w.writeInt32(static_cast<int32_t>(gameState.prevMapSavedGenInfo.mapType));
		w.writeInt32(gameState.prevMapReturnCoord->chunk.x);
		w.writeInt32(gameState.prevMapReturnCoord->chunk.y);
		w.writeInt32(gameState.prevMapReturnCoord->voxel.x);
		w.writeInt32(gameState.prevMapReturnCoord->voxel.y);
		w.writeInt32(gameState.prevMapReturnCoord->voxel.z);
	}

	// 3. WorldMapInstance (discovered/renamed dungeons & artifact flags)
	const int provinceCount = gameState.worldMapInst.provinces.getCount();
	w.writeInt32(provinceCount);
	for (int pi = 0; pi < provinceCount; pi++)
	{
		const ProvinceInstance &provInst = gameState.worldMapInst.provinces.get(pi);
		w.writeInt32(provInst.provinceDefID);
		const int locCount = provInst.locations.getCount();
		w.writeInt32(locCount);
		for (int li = 0; li < locCount; li++)
		{
			const LocationInstance &locInst = provInst.locations.get(li);
			w.writeBool(locInst.visible);
			w.writeBool(locInst.mainQuestDungeonUsed);
			w.writeString(locInst.nameOverride);
		}
	}

	// Snapshot active floor/map automap & removed entities before serializing section 4/5.
	game.gameState.snapshotActiveLevelAutomap(game);
	LevelStateKey activeLevelKey;
	const bool activeFogStoredInLevelStates = gameState.tryMakeActiveLevelStateKey(&activeLevelKey);

	// 4. Automap directions, notes & fallback fogOfWar (skipped when already captured in section 5 levelStates)
	w.writeUInt32(static_cast<uint32_t>(gameState.automapDirectionsDetailEntries.size()));
	for (const DialogueDirectionsDetailEntry &entry : gameState.automapDirectionsDetailEntries)
	{
		w.writeString(entry.buildingName);
		WriteWorldInt3(w, entry.entranceWorldVoxel);
	}

	w.writeUInt32(static_cast<uint32_t>(gameState.automapNoteEntries.size()));
	for (const AutomapNoteEntry &note : gameState.automapNoteEntries)
	{
		w.writeInt32(note.position.x);
		w.writeInt32(note.position.y);
		w.writeString(note.text);
		w.writeBool(note.inGameWorld);
	}

	if (activeFogStoredInLevelStates)
	{
		w.writeInt32(0);
	}
	else
	{
		const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
		const int loadedChunkCount = voxelChunkManager.getChunkCount();
		w.writeInt32(loadedChunkCount);
		for (int ci = 0; ci < loadedChunkCount; ci++)
		{
			const VoxelChunk &chunk = voxelChunkManager.getChunkAtIndex(ci);
			const int width = chunk.fogOfWar.getWidth();
			const int depth = chunk.fogOfWar.getHeight();
			w.writeInt32(chunk.position.x);
			w.writeInt32(chunk.position.y);
			w.writeInt32(width);
			w.writeInt32(depth);
			for (int z = 0; z < depth; z++)
			{
				for (int x = 0; x < width; x++)
				{
					const double fog = std::clamp(chunk.fogOfWar.get(x, z), 0.0, 1.0);
					w.writeUInt8(static_cast<uint8_t>(std::lround(fog * 255.0)));
				}
			}
		}
	}

	// 5. In-memory STATES (levelStates)
	w.writeUInt32(static_cast<uint32_t>(gameState.levelStates.size()));
	for (const LevelStateRecord &rec : gameState.levelStates)
	{
		w.writeInt32(rec.key.provinceDefID);
		w.writeInt32(rec.key.locationIndex);
		w.writeBool(rec.key.isFinalDungeon);
		w.writeInt32(rec.key.levelIndex);
		// SaveVersion >= 7: disambiguate map type and interior identity.
		w.writeInt32(static_cast<int32_t>(rec.key.mapType));
		w.writeInt32(static_cast<int32_t>(rec.key.interiorType));
		w.writeUInt32(rec.key.interiorIdentityHash);

		auto writeVoxelList = [&w](const std::vector<WorldInt3> &list)
		{
			w.writeUInt32(static_cast<uint32_t>(list.size()));
			for (const WorldInt3 &v : list) { WriteWorldInt3(w, v); }
		};
		writeVoxelList(rec.triggeredVoxels);
		writeVoxelList(rec.removedKeys);
		writeVoxelList(rec.unlockedLocks);
		writeVoxelList(rec.clearedWalls);
		writeVoxelList(rec.takenQuestItems);
		writeVoxelList(rec.removedGroundEntities);
		// SaveVersion >= 7: terrain spell edits.
		writeVoxelList(rec.createdWalls);
		writeVoxelList(rec.createdFloors);
		writeVoxelList(rec.destroyedFloors);

		// Per-floor fogOfWar and automap notes (SaveVersion >= 3)
		w.writeUInt32(static_cast<uint32_t>(rec.fogChunks.size()));
		for (const SavedFogChunk &fc : rec.fogChunks)
		{
			w.writeInt32(fc.chunkPos.x);
			w.writeInt32(fc.chunkPos.y);
			w.writeInt32(fc.width);
			w.writeInt32(fc.depth);
			w.writeBytes(fc.fogBytes.data(), fc.fogBytes.size());
		}

		w.writeUInt32(static_cast<uint32_t>(rec.automapNotes.size()));
		for (const AutomapNoteEntry &note : rec.automapNotes)
		{
			w.writeInt32(note.position.x);
			w.writeInt32(note.position.y);
			w.writeString(note.text);
			w.writeBool(note.inGameWorld);
		}
	}

	// 6. Visited shop & guild magic stock (SaveVersion >= 3)
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	auto writeStockList = [&w, &itemLibrary](const std::vector<ItemDefinitionID> &ids)
	{
		w.writeUInt32(static_cast<uint32_t>(ids.size()));
		for (const ItemDefinitionID id : ids)
		{
			w.writeInt32(id);
			const bool hasCustomDef = (id >= itemLibrary.getBaseCount()) && (id < itemLibrary.getCount());
			w.writeBool(hasCustomDef);
			if (hasCustomDef)
			{
				WriteItemDefinition(w, itemLibrary.getDefinition(id));
			}
		}
	};

	w.writeUInt32(static_cast<uint32_t>(gameState.shopVisits.size()));
	for (const ShopVisitStock &visit : gameState.shopVisits)
	{
		w.writeUInt32(visit.citySeed);
		w.writeUInt16(visit.door);
		w.writeBool(visit.gearReady);
		w.writeBool(visit.guildReady);
		writeStockList(visit.weapons);
		writeStockList(visit.armors);
		writeStockList(visit.guild);
	}

	// 7. Failed lockpick attempts on active floor (SaveVersion >= 7)
	w.writeUInt32(static_cast<uint32_t>(gameState.failedLockpickVoxels.size()));
	for (const WorldInt3 &v : gameState.failedLockpickVoxels)
	{
		WriteWorldInt3(w, v);
	}

	const std::string slotPath = MakeSlotFilePath(savesDir, slotIndex);
	const std::vector<uint8_t> &bytes = w.getData();
	if (!WriteFileAtomically(slotPath, bytes.data(), bytes.size()))
	{
		if (outError != nullptr) { *outError = "Failed while writing save file."; }
		return false;
	}

	if (!WriteNamesDat(savesDir, slotIndex, slotName))
	{
		if (outError != nullptr) { *outError = "Could not update NAMES.DAT."; }
		return false;
	}

	DebugLogFormat("Saved game to slot %d (\"%s\", %zu bytes).", slotIndex, slotName.c_str(), bytes.size());
	return true;
}

bool SaveManager::loadSlot(Game &game, int slotIndex, std::string *outError)
{
	if ((slotIndex < 0) || (slotIndex >= SaveManager::SlotCount))
	{
		if (outError != nullptr) { *outError = "Invalid save slot."; }
		return false;
	}

	const std::string savesDir = SaveManager::getSavesDirectory(game);
	const std::string slotPath = MakeSlotFilePath(savesDir, slotIndex);
	std::ifstream ifs(slotPath, std::ios::binary | std::ios::ate);
	if (!ifs.is_open())
	{
		if (outError != nullptr) { *outError = "No saved game in this slot."; }
		return false;
	}

	const std::streamsize fileSize = ifs.tellg();
	if (fileSize < 16)
	{
		if (outError != nullptr) { *outError = "Saved game file is corrupted."; }
		return false;
	}

	std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
	ifs.seekg(0, std::ios::beg);
	if (!ifs.read(reinterpret_cast<char*>(bytes.data()), fileSize))
	{
		if (outError != nullptr) { *outError = "Could not read saved game file."; }
		return false;
	}
	ifs.close();

	BinaryReader r(bytes.data(), bytes.size());
	const uint32_t magic = r.readUInt32();
	const uint32_t version = r.readUInt32();
	if (!r.ok() || (magic != SaveMagic) || (version == 0) || (version > SaveVersion))
	{
		if (outError != nullptr) { *outError = "Incompatible or corrupted save file."; }
		return false;
	}

	// Parse everything into local temporaries before touching live game state.
	const std::string displayName = r.readString();
	const std::string firstName = r.readString();
	const bool male = r.readBool();
	const CharacterRaceDefinitionID raceDefID = r.readInt32();
	const CharacterClassDefinitionID charClassDefID = r.readInt32();
	const int portraitID = r.readInt32();

	WorldDouble3 feetPos;
	feetPos.x = r.readDouble();
	feetPos.y = r.readDouble();
	feetPos.z = r.readDouble();
	const Degrees angleX = r.readDouble();
	const Degrees angleY = r.readDouble();

	const double maxHealth = r.readDouble();
	const double currentHealth = r.readDouble();
	const double maxStamina = r.readDouble();
	const double currentStamina = r.readDouble();
	const double maxSpellPoints = r.readDouble();
	const double currentSpellPoints = r.readDouble();
	const int level = r.readInt32();
	const int experience = r.readInt32();
	const int gold = r.readInt32();

	int attrMaxValues[PrimaryAttributes::COUNT]{};
	for (int i = 0; i < PrimaryAttributes::COUNT; i++)
	{
		attrMaxValues[i] = r.readInt32();
	}

	PlayerEffectsState effectsState;
	ReadEffectsState(r, effectsState, version);

	int keyInventory[ArenaItemUtils::DoorKeyCount]{};
	for (int i = 0; i < ArenaItemUtils::DoorKeyCount; i++)
	{
		keyInventory[i] = r.readInt32();
	}

	const uint32_t itemCount = r.readUInt32();
	std::vector<ParsedItemInstance> parsedItems;
	if (itemCount > 512u)
	{
		r.setFailed();
	}
	else
	{
		parsedItems.reserve(itemCount);
		for (uint32_t i = 0; i < itemCount; i++)
		{
			parsedItems.emplace_back(ReadParsedItemInstance(r, version));
		}
	}

	bool knownSpells[Player::StandardSpellCount]{};
	bool standardSpellRenamed[Player::StandardSpellCount]{};
	char standardSpellNames[Player::StandardSpellCount][33]{};
	for (int i = 0; i < Player::StandardSpellCount; i++)
	{
		knownSpells[i] = r.readBool();
		standardSpellRenamed[i] = r.readBool();
		r.readBytes(standardSpellNames[i], sizeof(standardSpellNames[i]));
		standardSpellNames[i][32] = '\0';
	}

	bool customSpellKnown[Player::CustomSpellCount]{};
	ArenaTypes::SpellData customSpells[Player::CustomSpellCount]{};
	for (int i = 0; i < Player::CustomSpellCount; i++)
	{
		customSpellKnown[i] = r.readBool();
		customSpells[i] = ReadSpellData(r);
	}
	const int selectedSpellIndex = r.readInt32();
	const int selectedPotionSlot = r.readInt32();

	struct ParsedRepairJob
	{
		bool taken = false;
		uint32_t readyAtMinute = 0;
		ParsedItemInstance item;
	};
	ParsedRepairJob parsedRepairJobs[Player::RepairJobCount];
	for (int i = 0; i < Player::RepairJobCount; i++)
	{
		parsedRepairJobs[i].taken = r.readBool();
		parsedRepairJobs[i].readyAtMinute = r.readUInt32();
		parsedRepairJobs[i].item = ReadParsedItemInstance(r, version);
	}

	const int blessing = r.readInt32();
	const uint32_t blessingWeek = r.readUInt32();
	const int lastDonation = r.readInt32();
	const uint32_t donatedAtMinute = r.readUInt32();

	const int staffPieces = r.readInt32();
	const bool staffDreamPending = r.readBool();
	const bool staffSpoken = r.readBool();
	const bool staffAgreed = r.readBool();
	const bool staffParchment = r.readBool();
	const bool staffPieceMarked = r.readBool();
	const bool staffReady = r.readBool();
	const bool staffEndingSeen = r.readBool();

	const int artifactStep = r.readInt32();
	const uint16_t artifactDone = r.readUInt16();
	const bool artifactOffered = r.readBool();
	const bool artifactInformantTold = r.readBool();
	const int artifactMapLocation = r.readInt32();
	const uint32_t artifactNameSeed = r.readUInt32();
	const uint32_t artifactInformantStartMinute = r.readUInt32();
	const int artifactInformantDays = r.readInt32();
	const int artifactInformantPrice = r.readInt32();
	const int artifactInformantProvinceDefID = r.readInt32();
	const int artifactInformantLocationIndex = r.readInt32();
	const uint16_t artifactInformantDoorOffset = r.readUInt16();
	const std::string artifactInformantTavernName = r.readString();
	const bool artifactInformantMet = r.readBool();
	const bool artifactInformantPriceNamed = r.readBool();
	const std::string artifactMapDungeonName = r.readString();
	const std::string artifactNextDungeonName = r.readString();
	const int artifactNextProvince = r.readInt32();
	const int artifactNextLocation = r.readInt32();
	const bool artifactHeld = r.readBool();
	const int artifactHeldStep = r.readInt32();
	const int artifactCondition = r.readInt32();
	const int artifactCharmDay = r.readInt32();
	const int ambushOpponentSpawnID = r.readInt32();
	const int ambushFactionRow = r.readInt32();

	QuestBoard questBoard;
	for (int i = 0; i < QuestBoard::SlotCount; i++) { ReadQuestRecord(r, questBoard.errands[i], version); }
	for (int i = 0; i < QuestBoard::SlotCount; i++) { ReadQuestRecord(r, questBoard.provinceQuests[i], version); }
	for (int i = 0; i < QuestBoard::FailureCount; i++)
	{
		questBoard.failures[i].stage = r.readInt32();
		questBoard.failures[i].locationIndex = r.readInt32();
		questBoard.failures[i].forgetAt = r.readUInt32();
	}
	const uint32_t logLineCount = r.readUInt32();
	if (logLineCount > 4096u)
	{
		r.setFailed();
	}
	else
	{
		questBoard.logLines.reserve(logLineCount);
		for (uint32_t i = 0; i < logLineCount; i++)
		{
			questBoard.logLines.emplace_back(r.readString());
		}
	}
	questBoard.seenProvinceDefID = r.readInt32();
	questBoard.seenLocationIndex = r.readInt32();
	questBoard.ambushCountdown = r.readInt32();

	// GameState
	const int year = r.readInt32();
	const int month = r.readInt32();
	const int day = r.readInt32();
	const int hours = r.readInt32();
	const int minutes = r.readInt32();
	const int seconds = r.readInt32();
	const double fracSecond = r.readDouble();

	ArenaWeatherType worldMapWeathers[GameState::WORLD_MAP_WEATHER_QUADRANT_COUNT]{};
	for (int i = 0; i < GameState::WORLD_MAP_WEATHER_QUADRANT_COUNT; i++)
	{
		worldMapWeathers[i] = static_cast<ArenaWeatherType>(r.readInt32());
	}
	const WeatherDefinition weatherDef = ReadWeatherDef(r);

	const int rentedRoomType = r.readInt32();
	const double rentedRoomSeconds = r.readDouble();
	int rentedRoomProvinceDefID = -1;
	int rentedRoomLocationIndex = -1;
	int rentedRoomDoorOffset = -1;
	if (version >= 5)
	{
		rentedRoomProvinceDefID = r.readInt32();
		rentedRoomLocationIndex = r.readInt32();
		rentedRoomDoorOffset = r.readInt32();
	}

	const ProvinceDefinitionID provinceDefID = r.readInt32();
	const int locationIndex = r.readInt32();
	const int activeLevelIndex = r.readInt32();
	const MapType activeMapType = static_cast<MapType>(r.readInt32());

	MapGenerationInteriorInfo interiorGenInfo;
	if (activeMapType == MapType::Interior)
	{
		const MapGenerationInteriorType genType = static_cast<MapGenerationInteriorType>(r.readInt32());
		const ArenaInteriorType outerInteriorType = static_cast<ArenaInteriorType>(r.readInt32());
		if (genType == MapGenerationInteriorType::Prefab)
		{
			const std::string mifName = r.readString();
			const ArenaInteriorType prefabInteriorType = static_cast<ArenaInteriorType>(r.readInt32());
			const bool hasRuler = r.readBool();
			const bool rulerIsMale = r.readBool();
			const std::string interiorDisplayName = r.readString();
			const bool hasDoorOffset = r.readBool();
			const uint16_t doorOffset = r.readUInt16();
			if (mifName.empty())
			{
				r.setFailed();
			}
			interiorGenInfo.initPrefab(
				mifName,
				prefabInteriorType,
				hasRuler ? std::optional<bool>(rulerIsMale) : std::nullopt,
				interiorDisplayName,
				hasDoorOffset ? std::optional<uint16_t>(doorOffset) : std::nullopt);
		}
		else if (genType == MapGenerationInteriorType::Dungeon)
		{
			LocationDungeonDefinition dungeonDef;
			const uint32_t seed = r.readUInt32();
			const int widthChunks = r.readInt32();
			const int heightChunks = r.readInt32();
			const bool isArtifactDungeon = r.readBool();
			if ((widthChunks < 1) || (widthChunks > 16) || (heightChunks < 1) || (heightChunks > 16))
			{
				r.setFailed();
			}
			else
			{
				dungeonDef.init(seed, widthChunks, heightChunks);
				interiorGenInfo.initDungeon(dungeonDef, isArtifactDungeon);
				interiorGenInfo.interiorType = outerInteriorType;
			}
		}
		else
		{
			r.setFailed();
		}
	}

	const bool hasPrevReturn = r.readBool();
	MapType prevMapType = static_cast<MapType>(-1);
	CoordInt3 prevMapReturnCoord;
	if (hasPrevReturn)
	{
		prevMapType = static_cast<MapType>(r.readInt32());
		prevMapReturnCoord.chunk.x = r.readInt32();
		prevMapReturnCoord.chunk.y = r.readInt32();
		prevMapReturnCoord.voxel.x = r.readInt32();
		prevMapReturnCoord.voxel.y = r.readInt32();
		prevMapReturnCoord.voxel.z = r.readInt32();
	}

	struct SavedLocState
	{
		bool visible;
		bool mainQuestDungeonUsed;
		std::string nameOverride;
	};
	struct SavedProvState
	{
		ProvinceDefinitionID provDefID;
		std::vector<SavedLocState> locs;
	};
	const int savedProvCount = r.readInt32();
	std::vector<SavedProvState> savedProvinces;
	if ((savedProvCount < 0) || (savedProvCount > 64))
	{
		r.setFailed();
	}
	else
	{
		savedProvinces.resize(savedProvCount);
		for (int pi = 0; pi < savedProvCount; pi++)
		{
			savedProvinces[pi].provDefID = r.readInt32();
			const int locCount = r.readInt32();
			if ((locCount < 0) || (locCount > 512))
			{
				r.setFailed();
				break;
			}
			savedProvinces[pi].locs.resize(locCount);
			for (int li = 0; li < locCount; li++)
			{
				savedProvinces[pi].locs[li].visible = r.readBool();
				savedProvinces[pi].locs[li].mainQuestDungeonUsed = r.readBool();
				savedProvinces[pi].locs[li].nameOverride = r.readString();
			}
		}
	}

	const uint32_t dirCount = r.readUInt32();
	std::vector<DialogueDirectionsDetailEntry> automapDirs;
	if (dirCount > 256u)
	{
		r.setFailed();
	}
	else
	{
		automapDirs.reserve(dirCount);
		for (uint32_t i = 0; i < dirCount; i++)
		{
			const std::string bName = r.readString();
			const WorldInt3 v = ReadWorldInt3(r);
			automapDirs.emplace_back(bName, v);
		}
	}

	const uint32_t noteCount = r.readUInt32();
	std::vector<AutomapNoteEntry> automapNotes;
	if (noteCount > 512u)
	{
		r.setFailed();
	}
	else
	{
		automapNotes.reserve(noteCount);
		for (uint32_t i = 0; i < noteCount; i++)
		{
			AutomapNoteEntry note;
			note.position.x = r.readInt32();
			note.position.y = r.readInt32();
			note.text = r.readString();
			note.inGameWorld = r.readBool();
			automapNotes.emplace_back(std::move(note));
		}
	}

	const int fogChunkCount = r.readInt32();
	std::vector<SavedFogChunk> fogChunks;
	if ((fogChunkCount < 0) || (fogChunkCount > 256))
	{
		r.setFailed();
	}
	else
	{
		fogChunks.reserve(fogChunkCount);
		for (int ci = 0; ci < fogChunkCount; ci++)
		{
			SavedFogChunk fc;
			fc.chunkPos.x = r.readInt32();
			fc.chunkPos.y = r.readInt32();
			fc.width = r.readInt32();
			fc.depth = r.readInt32();
			if ((fc.width <= 0) || (fc.width > 256) || (fc.depth <= 0) || (fc.depth > 256))
			{
				r.setFailed();
				break;
			}
			fc.fogBytes.resize(static_cast<size_t>(fc.width) * static_cast<size_t>(fc.depth));
			r.readBytes(fc.fogBytes.data(), fc.fogBytes.size());
			fogChunks.emplace_back(std::move(fc));
		}
	}

	const uint32_t levelStateCount = r.readUInt32();
	std::vector<LevelStateRecord> levelStates;
	if (levelStateCount > 4096u)
	{
		r.setFailed();
	}
	else
	{
		levelStates.reserve(levelStateCount);
		for (uint32_t i = 0; i < levelStateCount; i++)
		{
			LevelStateRecord rec;
			rec.key.provinceDefID = r.readInt32();
			rec.key.locationIndex = r.readInt32();
			rec.key.isFinalDungeon = r.readBool();
			rec.key.levelIndex = r.readInt32();
			if (version >= 7)
			{
				rec.key.mapType = static_cast<MapType>(r.readInt32());
				rec.key.interiorType = static_cast<ArenaInteriorType>(r.readInt32());
				rec.key.interiorIdentityHash = r.readUInt32();
			}
			auto readVoxelList = [&r](std::vector<WorldInt3> &list)
			{
				const uint32_t n = r.readUInt32();
				if (n > 4096u)
				{
					r.setFailed();
					return;
				}
				list.reserve(n);
				for (uint32_t k = 0; k < n; k++) { list.emplace_back(ReadWorldInt3(r)); }
			};
			readVoxelList(rec.triggeredVoxels);
			readVoxelList(rec.removedKeys);
			readVoxelList(rec.unlockedLocks);
			readVoxelList(rec.clearedWalls);
			readVoxelList(rec.takenQuestItems);
			if (version >= 6)
			{
				readVoxelList(rec.removedGroundEntities);
			}
			if (version >= 7)
			{
				readVoxelList(rec.createdWalls);
				readVoxelList(rec.createdFloors);
				readVoxelList(rec.destroyedFloors);
			}

			if (version >= 3)
			{
				const uint32_t fcCount = r.readUInt32();
				if (fcCount > 256u)
				{
					r.setFailed();
				}
				else
				{
					rec.fogChunks.reserve(fcCount);
					for (uint32_t fci = 0; fci < fcCount; fci++)
					{
						SavedFogChunk fc;
						fc.chunkPos.x = r.readInt32();
						fc.chunkPos.y = r.readInt32();
						fc.width = r.readInt32();
						fc.depth = r.readInt32();
						if ((fc.width <= 0) || (fc.width > 256) || (fc.depth <= 0) || (fc.depth > 256))
						{
							r.setFailed();
							break;
						}
						fc.fogBytes.resize(static_cast<size_t>(fc.width) * static_cast<size_t>(fc.depth));
						r.readBytes(fc.fogBytes.data(), fc.fogBytes.size());
						rec.fogChunks.emplace_back(std::move(fc));
					}
				}

				const uint32_t floorNoteCount = r.readUInt32();
				if (floorNoteCount > 512u)
				{
					r.setFailed();
				}
				else
				{
					rec.automapNotes.reserve(floorNoteCount);
					for (uint32_t ni = 0; ni < floorNoteCount; ni++)
					{
						AutomapNoteEntry note;
						note.position.x = r.readInt32();
						note.position.y = r.readInt32();
						note.text = r.readString();
						note.inGameWorld = r.readBool();
						rec.automapNotes.emplace_back(std::move(note));
					}
				}
			}

			levelStates.emplace_back(std::move(rec));
		}
	}

	struct ParsedShopStockEntry
	{
		ItemDefinitionID id = -1;
		bool hasCustomDef = false;
		ItemDefinition customDef;
	};
	struct ParsedShopVisitStock
	{
		uint32_t citySeed = 0;
		uint16_t door = 0;
		bool gearReady = false;
		bool guildReady = false;
		std::vector<ParsedShopStockEntry> weapons;
		std::vector<ParsedShopStockEntry> armors;
		std::vector<ParsedShopStockEntry> guild;
	};

	std::vector<ParsedShopVisitStock> parsedShopVisits;
	if (version >= 3)
	{
		auto readStockList = [&r](std::vector<ParsedShopStockEntry> &outEntries)
		{
			const uint32_t count = r.readUInt32();
			if (count > 512u)
			{
				r.setFailed();
				return;
			}
			outEntries.reserve(count);
			for (uint32_t k = 0; k < count; k++)
			{
				ParsedShopStockEntry entry;
				entry.id = r.readInt32();
				entry.hasCustomDef = r.readBool();
				if (entry.hasCustomDef)
				{
					entry.customDef = ReadItemDefinition(r);
				}
				outEntries.emplace_back(std::move(entry));
			}
		};

		const uint32_t shopVisitCount = r.readUInt32();
		if (shopVisitCount > 4096u)
		{
			r.setFailed();
		}
		else
		{
			parsedShopVisits.reserve(shopVisitCount);
			for (uint32_t si = 0; si < shopVisitCount; si++)
			{
				ParsedShopVisitStock visit;
				visit.citySeed = r.readUInt32();
				visit.door = r.readUInt16();
				visit.gearReady = r.readBool();
				visit.guildReady = r.readBool();
				readStockList(visit.weapons);
				readStockList(visit.armors);
				readStockList(visit.guild);
				parsedShopVisits.emplace_back(std::move(visit));
			}
		}
	}

	std::vector<WorldInt3> loadedFailedLockpicks;
	if (version >= 7)
	{
		const uint32_t failedLockCount = r.readUInt32();
		if (failedLockCount > 64u)
		{
			r.setFailed();
		}
		else
		{
			loadedFailedLockpicks.reserve(failedLockCount);
			for (uint32_t i = 0; i < failedLockCount; i++)
			{
				loadedFailedLockpicks.emplace_back(ReadWorldInt3(r));
			}
		}
	}

	if (!r.ok() || !r.atEnd())
	{
		if (outError != nullptr) { *outError = "Saved game file is truncated or invalid."; }
		return false;
	}

	if (displayName.empty())
	{
		if (outError != nullptr) { *outError = "Invalid player name in save file."; }
		return false;
	}

	if ((portraitID < 0) || (portraitID >= 10))
	{
		if (outError != nullptr) { *outError = "Invalid character portrait in save file."; }
		return false;
	}

	if (!std::isfinite(feetPos.x) || !std::isfinite(feetPos.y) || !std::isfinite(feetPos.z) ||
		!std::isfinite(angleX) || !std::isfinite(angleY) ||
		!std::isfinite(maxHealth) || !std::isfinite(currentHealth) || (maxHealth <= 0.0) ||
		!std::isfinite(maxStamina) || !std::isfinite(currentStamina) || (maxStamina <= 0.0) ||
		!std::isfinite(maxSpellPoints) || !std::isfinite(currentSpellPoints) || (maxSpellPoints < 0.0) ||
		!std::isfinite(rentedRoomSeconds) || (rentedRoomSeconds < 0.0))
	{
		if (outError != nullptr) { *outError = "Invalid numeric player state in save file."; }
		return false;
	}

	if ((year < 1) || (month < 0) || (month >= ArenaDateUtils::MONTHS_PER_YEAR) ||
		(day < 0) || (day >= ArenaDateUtils::DAYS_PER_MONTH) ||
		(hours < 0) || (hours >= 24) || (minutes < 0) || (minutes >= 60) ||
		(seconds < 0) || (seconds >= 60) ||
		!std::isfinite(fracSecond) || (fracSecond < 0.0) || (fracSecond >= 1.0))
	{
		if (outError != nullptr) { *outError = "Invalid date or time in save file."; }
		return false;
	}

	for (int i = 0; i < GameState::WORLD_MAP_WEATHER_QUADRANT_COUNT; i++)
	{
		if (!IsValidWeatherType(worldMapWeathers[i]))
		{
			if (outError != nullptr) { *outError = "Invalid weather state in save file."; }
			return false;
		}
	}

	const Degrees clampedAngleY = std::clamp(angleY, -89.9, 89.9);
	const double safeCurrentHealth = std::clamp(currentHealth, 0.0, maxHealth);
	const double safeCurrentStamina = std::clamp(currentStamina, 0.0, maxStamina);
	const double safeCurrentSpellPoints = std::clamp(currentSpellPoints, 0.0, maxSpellPoints);
	const int safeLevel = std::max(1, level);
	const int safeExperience = std::max(0, experience);
	const int safeGold = std::max(0, gold);

	const CharacterRaceLibrary &raceLibrary = CharacterRaceLibrary::getInstance();
	if ((raceDefID < 0) || (raceDefID >= raceLibrary.getDefinitionCount()))
	{
		if (outError != nullptr) { *outError = "Invalid character race in save file."; }
		return false;
	}

	const CharacterClassLibrary &classLibrary = CharacterClassLibrary::getInstance();
	if ((charClassDefID < 0) || (charClassDefID >= classLibrary.getDefinitionCount()))
	{
		if (outError != nullptr) { *outError = "Invalid character class in save file."; }
		return false;
	}

	// Build MapDefinition before mutating live GameState or ItemLibrary so failures leave current game intact.
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	if ((provinceDefID < 0) || (provinceDefID >= provinceLibrary.getProvinceCount()))
	{
		if (outError != nullptr) { *outError = "Invalid province in save file."; }
		return false;
	}

	const ProvinceDefinition &provinceDef = provinceLibrary.getDefinition(provinceDefID);
	if ((locationIndex < 0) || (locationIndex >= static_cast<int>(provinceDef.locations.size())))
	{
		if (outError != nullptr) { *outError = "Invalid location in save file."; }
		return false;
	}
	const LocationDefinition &locationDef = provinceDef.locations[locationIndex];

	MapDefinition mapDef;
	const int starCount = SkyUtils::getStarCountFromDensity(game.options.getMisc_StarDensity());
	if (activeMapType == MapType::City)
	{
		if (locationDef.type != LocationDefinitionType::City)
		{
			if (outError != nullptr) { *outError = "Saved city location is invalid."; }
			return false;
		}
		MapGenerationCityInfo cityGenInfo;
		cityGenInfo.init(locationDef.city, provinceDef.originalProvinceIndex);
		SkyGenerationExteriorInfo skyGenInfo;
		skyGenInfo.init(locationDef.city.climateType, weatherDef, day, starCount,
			locationDef.city.citySeed, locationDef.city.skySeed, provinceDef.hasAnimatedDistantLand);
		if (!mapDef.initCity(cityGenInfo, skyGenInfo, game.textureManager))
		{
			if (outError != nullptr) { *outError = "Could not rebuild city map."; }
			return false;
		}
	}
	else if (activeMapType == MapType::Wilderness)
	{
		if (locationDef.type != LocationDefinitionType::City)
		{
			if (outError != nullptr) { *outError = "Saved wilderness location is invalid."; }
			return false;
		}
		MapGenerationWildInfo wildGenInfo;
		wildGenInfo.init(locationDef.city, locationDef.city.citySeed);
		SkyGenerationExteriorInfo skyGenInfo;
		skyGenInfo.init(locationDef.city.climateType, weatherDef, day, starCount,
			locationDef.city.citySeed, locationDef.city.skySeed, provinceDef.hasAnimatedDistantLand);
		if (!mapDef.initWild(wildGenInfo, skyGenInfo, game.textureManager))
		{
			if (outError != nullptr) { *outError = "Could not rebuild wilderness map."; }
			return false;
		}
	}
	else if (activeMapType == MapType::Interior)
	{
		if (!mapDef.initInterior(interiorGenInfo, game.textureManager))
		{
			if (outError != nullptr) { *outError = "Could not rebuild interior map."; }
			return false;
		}
	}
	else
	{
		if (outError != nullptr) { *outError = "Unsupported map type in save file."; }
		return false;
	}

	// All validation & map rebuilding succeeded: now resolve custom ItemDefinitions into ItemLibrary.
	ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	std::vector<ItemInstance> items;
	items.reserve(parsedItems.size());
	int resolvedSelectedPotionSlot = -1;
	for (size_t i = 0; i < parsedItems.size(); i++)
	{
		const ItemInstance item = ResolveParsedItemInstance(parsedItems[i], itemLibrary);
		if (item.isValid())
		{
			if (static_cast<int>(i) == selectedPotionSlot)
			{
				const ItemDefinition &def = itemLibrary.getDefinition(item.defID);
				if (def.type == ItemType::Consumable)
				{
					resolvedSelectedPotionSlot = static_cast<int>(items.size());
				}
			}
			items.emplace_back(item);
		}
	}

	RepairJob repairJobs[Player::RepairJobCount];
	for (int i = 0; i < Player::RepairJobCount; i++)
	{
		repairJobs[i].taken = parsedRepairJobs[i].taken;
		repairJobs[i].readyAtMinute = parsedRepairJobs[i].readyAtMinute;
		repairJobs[i].item = ResolveParsedItemInstance(parsedRepairJobs[i].item, itemLibrary);
		if (!repairJobs[i].item.isValid())
		{
			repairJobs[i].taken = false;
		}
	}

	std::vector<ShopVisitStock> loadedShopVisits;
	loadedShopVisits.reserve(parsedShopVisits.size());
	auto resolveStockList = [&itemLibrary](const std::vector<ParsedShopStockEntry> &entries, std::vector<ItemDefinitionID> &outIds)
	{
		outIds.reserve(entries.size());
		for (const ParsedShopStockEntry &entry : entries)
		{
			ItemDefinitionID id = entry.id;
			if (entry.hasCustomDef)
			{
				id = itemLibrary.findOrAddDefinition(entry.customDef);
			}
			if ((id >= 0) && (id < itemLibrary.getCount()))
			{
				outIds.emplace_back(id);
			}
		}
	};
	for (const ParsedShopVisitStock &parsedVisit : parsedShopVisits)
	{
		ShopVisitStock visit;
		visit.citySeed = parsedVisit.citySeed;
		visit.door = parsedVisit.door;
		visit.gearReady = parsedVisit.gearReady;
		visit.guildReady = parsedVisit.guildReady;
		resolveStockList(parsedVisit.weapons, visit.weapons);
		resolveStockList(parsedVisit.armors, visit.armors);
		resolveStockList(parsedVisit.guild, visit.guild);
		loadedShopVisits.emplace_back(std::move(visit));
	}

	// Now commit all loaded state to GameState, DialogueManager & Player.
	GameState &gameState = game.gameState;
	gameState.clearSession();
	gameState.init(game.arenaRandom);
	game.dialogueManager.clearSession();

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	PrimaryAttributes attrs;
	attrs.init(raceDefID, male, exeData);
	Span<PrimaryAttribute> attrSpan = attrs.getView();
	for (int i = 0; i < PrimaryAttributes::COUNT; i++)
	{
		attrSpan[i].maxValue = std::clamp(attrMaxValues[i], 1, 100);
	}

	Player &p = game.player;
	p.init(displayName, male, raceDefID, charClassDefID, portraitID, attrs,
		static_cast<int>(maxHealth), static_cast<int>(maxStamina), static_cast<int>(maxSpellPoints), safeGold,
		game.options.getMisc_GhostMode(), exeData, game.physicsSystem);

	p.firstName = firstName;
	p.maxHealth = maxHealth;
	p.currentHealth = safeCurrentHealth;
	p.maxStamina = maxStamina;
	p.currentStamina = safeCurrentStamina;
	p.maxSpellPoints = maxSpellPoints;
	p.currentSpellPoints = safeCurrentSpellPoints;
	p.level = safeLevel;
	p.experience = safeExperience;
	p.gold = safeGold;
	p.effectsState = effectsState;
	for (int i = 0; i < ArenaItemUtils::DoorKeyCount; i++)
	{
		p.keyInventory[i] = keyInventory[i];
	}

	p.inventory.clear();
	for (const ItemInstance &item : items)
	{
		p.inventory.insertCopy(item);
	}

	// Recompute gearAttributeBonus for v1-v2 saves that did not serialize it, preventing negative attribute drift on unequip.
	if (version < 3)
	{
		std::fill(std::begin(p.effectsState.gearAttributeBonus), std::end(p.effectsState.gearAttributeBonus), 0);
		for (int i = 0; i < p.inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &slot = p.inventory.getSlot(i);
			if (!slot.isValid() || !slot.isEquipped || (slot.enchantmentBonusApplied <= 0))
			{
				continue;
			}
			const ItemDefinition &def = itemLibrary.getDefinition(slot.defID);
			int attrIndex = -1;
			if ((def.type == ItemType::Accessory) && def.accessory.isAttributeEnhancing()) { attrIndex = def.accessory.attributeID; }
			else if (def.type == ItemType::Armor) { attrIndex = def.armor.enchantAttribute; }
			else if (def.type == ItemType::Shield) { attrIndex = def.shield.enchantAttribute; }
			else if (def.type == ItemType::Weapon) { attrIndex = def.weapon.enchantAttribute; }
			if ((attrIndex >= 0) && (attrIndex < PrimaryAttributes::COUNT))
			{
				p.effectsState.gearAttributeBonus[attrIndex] += slot.enchantmentBonusApplied;
			}
		}
	}

	p.setWeaponAnimationFromItem(p.getEquippedWeaponItemDefID());

	for (int i = 0; i < Player::StandardSpellCount; i++)
	{
		p.knownSpells[i] = knownSpells[i];
		p.standardSpellRenamed[i] = standardSpellRenamed[i];
		std::memcpy(p.standardSpellNames[i], standardSpellNames[i], sizeof(p.standardSpellNames[i]));
	}
	for (int i = 0; i < Player::CustomSpellCount; i++)
	{
		p.customSpellKnown[i] = customSpellKnown[i];
		p.customSpells[i] = customSpells[i];
	}

	const bool validStandardSpell = (selectedSpellIndex >= 0) && (selectedSpellIndex < Player::StandardSpellCount) && p.knownSpells[selectedSpellIndex];
	const bool validCustomSpell = (selectedSpellIndex >= Player::StandardSpellCount) &&
		(selectedSpellIndex < (Player::StandardSpellCount + Player::CustomSpellCount)) &&
		p.customSpellKnown[selectedSpellIndex - Player::StandardSpellCount];
	p.selectedSpellIndex = (validStandardSpell || validCustomSpell) ? selectedSpellIndex : -1;
	p.selectedPotionSlot = resolvedSelectedPotionSlot;
	for (int i = 0; i < Player::RepairJobCount; i++)
	{
		p.repairJobs[i] = repairJobs[i];
	}
	p.blessing = blessing;
	p.blessingWeek = blessingWeek;
	p.lastDonation = lastDonation;
	p.donatedAtMinute = donatedAtMinute;

	p.staffPieces = staffPieces;
	p.staffDreamPending = staffDreamPending;
	p.staffSpoken = staffSpoken;
	p.staffAgreed = staffAgreed;
	p.staffParchment = staffParchment;
	p.staffPieceMarked = staffPieceMarked;
	p.staffReady = staffReady;
	p.staffEndingSeen = staffEndingSeen;

	p.artifactStep = artifactStep;
	p.artifactDone = artifactDone;
	p.artifactOffered = artifactOffered;
	p.artifactInformantTold = artifactInformantTold;
	p.artifactMapLocation = artifactMapLocation;
	p.artifactNameSeed = artifactNameSeed;
	p.artifactInformantStartMinute = artifactInformantStartMinute;
	p.artifactInformantDays = artifactInformantDays;
	p.artifactInformantPrice = artifactInformantPrice;
	p.artifactInformantProvinceDefID = artifactInformantProvinceDefID;
	p.artifactInformantLocationIndex = artifactInformantLocationIndex;
	p.artifactInformantDoorOffset = artifactInformantDoorOffset;
	p.artifactInformantTavernName = artifactInformantTavernName;
	p.artifactInformantMet = artifactInformantMet;
	p.artifactInformantPriceNamed = artifactInformantPriceNamed;
	p.artifactMapDungeonName = artifactMapDungeonName;
	p.artifactNextDungeonName = artifactNextDungeonName;
	p.artifactNextProvince = artifactNextProvince;
	p.artifactNextLocation = artifactNextLocation;
	p.artifactHeld = artifactHeld;
	p.artifactHeldStep = artifactHeldStep;
	p.artifactCondition = artifactCondition;
	p.artifactCharmDay = artifactCharmDay;
	p.ambushOpponentSpawnID = ambushOpponentSpawnID;
	p.ambushFactionRow = ambushFactionRow;

	p.quests = std::move(questBoard);

	// GameState fields
	gameState.date = Date(year, month, day);
	gameState.clock.init(hours, minutes, seconds, fracSecond);
	for (int i = 0; i < GameState::WORLD_MAP_WEATHER_QUADRANT_COUNT; i++)
	{
		gameState.worldMapWeathers[i] = worldMapWeathers[i];
	}
	gameState.weatherDef = weatherDef;
	gameState.tavernRentedRoomState.roomType = rentedRoomType;
	gameState.tavernRentedRoomState.remainingSeconds = rentedRoomSeconds;
	gameState.tavernRentedRoomState.provinceDefID = rentedRoomProvinceDefID;
	gameState.tavernRentedRoomState.locationIndex = rentedRoomLocationIndex;
	gameState.tavernRentedRoomState.doorVoxelOffset = rentedRoomDoorOffset;

	for (const SavedProvState &sp : savedProvinces)
	{
		if ((sp.provDefID >= 0) && (sp.provDefID < gameState.worldMapInst.provinces.getCount()))
		{
			ProvinceInstance &provInst = gameState.worldMapInst.getProvinceFromDefinition(sp.provDefID);
			const int n = std::min(static_cast<int>(sp.locs.size()), provInst.locations.getCount());
			for (int li = 0; li < n; li++)
			{
				LocationInstance &locInst = provInst.locations.get(li);
				locInst.visible = sp.locs[li].visible;
				locInst.mainQuestDungeonUsed = sp.locs[li].mainQuestDungeonUsed;
				locInst.nameOverride = sp.locs[li].nameOverride;
			}
		}
	}

	gameState.levelStates = std::move(levelStates);
	gameState.shopVisits = std::move(loadedShopVisits);

	PendingLoadedGameState &pending = gameState.pendingLoadedState;
	pending.clear();
	pending.active = true;
	pending.activeLevelIndex = activeLevelIndex;
	pending.playerFeetPosition = feetPos;
	pending.playerAngleX = angleX;
	pending.playerAngleY = clampedAngleY;
	pending.hasPrevMapReturn = hasPrevReturn;
	pending.prevMapType = prevMapType;
	pending.prevMapReturnCoord = prevMapReturnCoord;
	pending.automapDirections = std::move(automapDirs);
	pending.automapNotes = std::move(automapNotes);
	pending.fogChunks = std::move(fogChunks);
	pending.failedLockpickVoxels = std::move(loadedFailedLockpicks);

	const ArenaInteriorType loadedInteriorType = (activeMapType == MapType::Interior) ? mapDef.getSubDefinition().interior.interiorType : static_cast<ArenaInteriorType>(-1);
	const bool loadedIsFinalDungeon = (activeMapType == MapType::Interior) && mapDef.getSubDefinition().interior.isFinalDungeon;
	GameState::SceneChangeMusicFunc musicFunc = [activeMapType, loadedInteriorType, loadedIsFinalDungeon](Game &g) -> const MusicDefinition*
	{
		if (activeMapType == MapType::Interior)
		{
			if (loadedIsFinalDungeon)
			{
				return MusicUtils::getMainQuestCinematicEndingMusicDefinition(g.random);
			}
			if ((loadedInteriorType == ArenaInteriorType::Dungeon) || (loadedInteriorType == ArenaInteriorType::Crypt))
			{
				return MusicUtils::getRandomDungeonMusicDefinition(g.random);
			}
			const InteriorMusicType interiorMusicType = MusicUtils::getInteriorMusicType(loadedInteriorType);
			return MusicLibrary::getInstance().getRandomMusicDefinitionIf(MusicType::Interior, g.random,
				[interiorMusicType](const MusicDefinition &def)
			{
				return def.interior.type == interiorMusicType;
			});
		}
		return MusicUtils::getExteriorMusicDefinition(g.gameState.getWeatherDefinition(), g.gameState.getClock(), g.random);
	};

	const GameState::WorldMapLocationIDs locIDs(provinceDefID, locationIndex);
	gameState.queueMapDefChange(std::move(mapDef), std::nullopt, std::nullopt, VoxelInt2::Zero, locIDs, true, weatherDef);
	gameState.queueMusicOnSceneChange(musicFunc);
	GameWorldUI::state.initInfo.textPopUpMessage.clear();
	game.setNextContext(GameWorldUI::ContextName);

	DebugLogFormat("Loaded game from slot %d.", slotIndex);
	return true;
}

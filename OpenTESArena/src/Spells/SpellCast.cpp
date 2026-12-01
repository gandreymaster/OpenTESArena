#include <algorithm>
#include <cstdint>
#include <string>

#include "SpellCast.h"
#include "../Assets/ArenaSoundName.h"
#include "../Assets/ArenaTypes.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/ExeData.h"
#include "../Combat/CombatLogic.h"
#include "../Entities/ArenaEntityUtils.h"
#include "../Entities/EntityChunkManager.h"
#include "../Game/Game.h"
#include "../Items/ItemLibrary.h"
#include "../Interface/GameWorldUiMVC.h"
#include "../Interface/GameWorldUiState.h"
#include "../Math/Constants.h"
#include "../Math/Random.h"
#include "../Player/Player.h"
#include "../Stats/ArenaStatUtils.h"
#include "../Stats/CharacterClassDefinition.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Stats/CharacterRaceLibrary.h"
#include "../Assets/MIFUtils.h"
#include "../Voxels/VoxelChunkManager.h"
#include "../World/MapType.h"
#include "../Stats/PrimaryAttribute.h"

#include "components/utilities/Span.h"

namespace
{
	enum class SpellDelivery
	{
		Self,
		Touch,
		Aim,
		Area
	};

	struct EffectWords
	{
		uint16_t base;
		uint16_t perLevel;
		uint16_t low;
		uint16_t high;
		uint16_t divisor;
		uint16_t extra;
	};

	struct SpellRoll
	{
		int healthDelta;
		int spellPointDelta;
		int staminaDelta;
		bool kill;
		bool applied;
		bool unimplemented;
		bool causeDisease;
		bool causePoison;
		int poisonDamagePerSecond;
		int poisonSeconds;
		bool causeParalysis;
		bool causeCurse;
		int curseAmount;
		bool cureDisease;
		bool curePoison;
		bool cureParalysis;
		bool cureCurse;
		int absorbGained;
		int resistPercent[5];
		int resistSeconds[5];
		int effectSeconds;
		int damageElement;
		int attributeDelta[8];
		int attributeSeconds[8];
		int restoreAttributeAmount[8];
		bool invisible;
		bool sanctuary;
		bool silence;
		bool levitate;
		bool light;
		bool lightMissile;
		int lightStrength;
		bool spellAbsorbChance;
		bool reflect;
		bool resistSpells;
		int chancePercent;
		bool openSpell;
		bool lockSpell;
		int openPower;
		int doorSpellLevel;
		int wallCharges;
		int floorCharges;
		int leechAttribute;
		int leechAmount;
		int burnPerSecond;
		int burnSeconds;
		bool regen;
		int regenAmount;
		int regenPeriod;
		bool failed;
		PlayerEffectsState::IncomingSpellDefense defense;

		SpellRoll()
		{
			this->healthDelta = 0;
			this->spellPointDelta = 0;
			this->staminaDelta = 0;
			this->kill = false;
			this->applied = false;
			this->unimplemented = false;
			this->causeDisease = false;
			this->causePoison = false;
			this->poisonDamagePerSecond = 0;
			this->poisonSeconds = 0;
			this->causeParalysis = false;
			this->causeCurse = false;
			this->curseAmount = 0;
			this->cureDisease = false;
			this->curePoison = false;
			this->cureParalysis = false;
			this->cureCurse = false;
			this->absorbGained = 0;
			std::fill(std::begin(this->resistPercent), std::end(this->resistPercent), 0);
			std::fill(std::begin(this->resistSeconds), std::end(this->resistSeconds), 0);
			this->effectSeconds = 0;
			this->damageElement = -1;
			std::fill(std::begin(this->attributeDelta), std::end(this->attributeDelta), 0);
			std::fill(std::begin(this->attributeSeconds), std::end(this->attributeSeconds), 0);
			std::fill(std::begin(this->restoreAttributeAmount), std::end(this->restoreAttributeAmount), 0);
			this->invisible = false;
			this->sanctuary = false;
			this->silence = false;
			this->levitate = false;
			this->light = false;
			this->lightMissile = false;
			this->lightStrength = 0;
			this->spellAbsorbChance = false;
			this->reflect = false;
			this->resistSpells = false;
			this->chancePercent = 0;
			this->openSpell = false;
			this->lockSpell = false;
			this->openPower = 0;
			this->doorSpellLevel = 0;
			this->wallCharges = 0;
			this->floorCharges = 0;
			this->leechAttribute = -1;
			this->leechAmount = 0;
			this->burnPerSecond = 0;
			this->burnSeconds = 0;
			this->regen = false;
			this->regenAmount = 0;
			this->regenPeriod = 1;
			this->failed = false;
			this->defense = PlayerEffectsState::IncomingSpellDefense::None;
		}
	};

	std::string getSpellName(const ArenaTypes::SpellData &spell)
	{
		int length = 0;
		while ((length < static_cast<int>(spell.name.size())) && (spell.name[length] != '\0'))
		{
			length++;
		}

		std::string name(spell.name.data(), spell.name.data() + length);
		while (!name.empty() && (name.back() == ' '))
		{
			name.pop_back();
		}

		return name;
	}

	bool hasActiveEffect(const ArenaTypes::SpellData &spell)
	{
		for (int i = 0; i < static_cast<int>(spell.effects.size()); i++)
		{
			if (spell.effects[i] < ExeDataSpells::KindCount)
			{
				return true;
			}
		}

		return false;
	}

	EffectWords getEffectWords(const ArenaTypes::SpellData &spell, int effectIndex)
	{
		EffectWords words;
		words.base = spell.params[0][effectIndex];
		words.perLevel = spell.params[1][effectIndex];
		words.low = spell.params[2][effectIndex];
		words.high = spell.params[3][effectIndex];
		words.divisor = spell.params[4][effectIndex];
		words.extra = spell.params[5][effectIndex];
		return words;
	}

	SpellDelivery getDelivery(const ArenaTypes::SpellData &spell)
	{
		const int8_t targetType = static_cast<int8_t>(spell.targetType);
		const bool aimedFlag = (spell.flags & 0x80) != 0;
		if (aimedFlag || (targetType == 2) || (targetType == 4))
		{
			return SpellDelivery::Aim;
		}

		if (targetType <= 0)
		{
			return SpellDelivery::Self;
		}

		if (targetType == 1)
		{
			return SpellDelivery::Touch;
		}

		return SpellDelivery::Area;
	}

	int getSpellPointCost(const ArenaTypes::SpellData &spell, int playerLevel)
	{
		int divisor = playerLevel;
		if (divisor <= 0)
		{
			divisor = 1;
		}

		return static_cast<int>(spell.cost) / divisor;
	}

	uint16_t casterLevelFromPlayer(int playerLevel)
	{
		const int level = playerLevel;
		if (level <= 0)
		{
			return 1;
		}

		return static_cast<uint16_t>(level);
	}

	bool tryRange(ArenaRandom &random, uint16_t lo, uint16_t hiExclusive, uint16_t *outValue)
	{
		const uint16_t span = static_cast<uint16_t>(hiExclusive - lo);
		if (span == 0)
		{
			return false;
		}

		const uint16_t roll = static_cast<uint16_t>(random.next() % span);
		*outValue = static_cast<uint16_t>(roll + lo);
		return true;
	}

	bool tryPerLevelQuotient(uint16_t casterLevel, uint16_t divisor, uint16_t *outValue)
	{
		if (divisor == 0)
		{
			return false;
		}

		*outValue = static_cast<uint16_t>(casterLevel / divisor);
		return true;
	}

	bool tryScaledRange(ArenaRandom &random, uint16_t casterLevel, const EffectWords &words, uint16_t *outLow)
	{
		uint16_t rolled = 0;
		uint16_t quotient = 0;
		if (!tryRange(random, words.low, static_cast<uint16_t>(words.high + 1), &rolled) ||
			!tryPerLevelQuotient(casterLevel, words.divisor, &quotient))
		{
			return false;
		}

		const uint32_t product = static_cast<uint32_t>(quotient) * rolled;
		*outLow = static_cast<uint16_t>(product);
		return true;
	}

	bool tryNegatedSum(ArenaRandom &random, uint16_t casterLevel, const EffectWords &words, uint16_t *outValue)
	{
		uint16_t first = 0;
		uint16_t second = 0;
		if (!tryRange(random, words.base, static_cast<uint16_t>(words.perLevel + 1), &first) ||
			!tryScaledRange(random, casterLevel, words, &second))
		{
			return false;
		}

		const uint16_t sum = static_cast<uint16_t>(second + first);
		*outValue = static_cast<uint16_t>(0 - sum);
		return true;
	}

	bool tryHealSum(ArenaRandom &random, uint16_t casterLevel, const EffectWords &words, uint16_t *outValue)
	{
		uint16_t first = 0;
		uint16_t second = 0;
		if (!tryRange(random, words.base, static_cast<uint16_t>(words.perLevel + 1), &first) ||
			!tryScaledRange(random, casterLevel, words, &second))
		{
			return false;
		}

		*outValue = static_cast<uint16_t>(second + first);
		return true;
	}

	bool tryInstantDeath(ArenaRandom &random, uint16_t casterLevel, const EffectWords &words)
	{
		uint16_t quotient = 0;
		if (!tryPerLevelQuotient(casterLevel, words.divisor, &quotient))
		{
			return false;
		}

		const uint16_t scaled = static_cast<uint16_t>(static_cast<uint32_t>(quotient) * words.perLevel);
		const uint16_t chance = static_cast<uint16_t>(scaled + words.base);
		const uint16_t percent = static_cast<uint16_t>(random.next() % 100);
		return percent < chance;
	}

	uint16_t resolveHandler(const ExeDataSpells &tables, uint8_t kind, uint8_t subKind)
	{
		if (kind >= ExeDataSpells::KindCount)
		{
			return 0;
		}

		const uint16_t kindHandler = tables.readWord(ExeDataSpells::KindTableOffset + (kind * 2));
		int subTable = 0;
		switch (kindHandler)
		{
		case 0x004F:
			subTable = 0x8414;
			break;
		case 0x0142:
			subTable = 0x841E;
			break;
		case 0x01B3:
			subTable = 0x8424;
			break;
		case 0x020C:
			subTable = 0x842A;
			break;
		case 0x0278:
			subTable = 0x8432;
			break;
		case 0x037D:
			subTable = 0x8438;
			break;
		case 0x03F2:
			return 0x0404;
		case 0x0497:
			return 0x04A6;
		case 0x04FA:
			subTable = 0x8442;
			break;
		case 0x05CE:
			subTable = 0x844A;
			break;
		default:
			return kindHandler;
		}

		return tables.readWord(subTable + (subKind * 2));
	}

	bool isNoOpHandler(uint16_t handler)
	{
		switch (handler)
		{
		case 0x00CB:
		case 0x03C0:
		case 0x03F1:
		case 0x0712:
			return true;
		default:
			return false;
		}
	}

	bool trySpellSuccess(ArenaRandom &random, uint16_t casterLevel, const EffectWords &words)
	{
		if (words.divisor == 0)
		{
			return true;
		}

		uint16_t quotient = 0;
		if (!tryPerLevelQuotient(casterLevel, words.divisor, &quotient))
		{
			return false;
		}

		const uint16_t chance = static_cast<uint16_t>((static_cast<uint32_t>(quotient) * words.perLevel) + words.base);
		const uint16_t percent = static_cast<uint16_t>(random.next() % 100);
		return percent < chance;
	}

	int perLevelProduct(uint16_t casterLevel, uint16_t divisor, uint16_t factor)
	{
		if (divisor == 0)
		{
			return static_cast<int>(casterLevel) * static_cast<int>(factor);
		}

		return (static_cast<int>(casterLevel) / static_cast<int>(divisor)) * static_cast<int>(factor);
	}

	int strength08b7(uint16_t casterLevel, const EffectWords &words)
	{
		return perLevelProduct(casterLevel, words.divisor, words.perLevel);
	}

	int duration08c3(uint16_t casterLevel, const EffectWords &words)
	{
		const int extra = static_cast<int>(words.extra);
		const int scaled = perLevelProduct(casterLevel, words.low, static_cast<uint16_t>(extra));
		return std::max(scaled + extra, 1);
	}

	int effectSeconds(uint16_t casterLevel, const EffectWords &words)
	{
		// 2CDD:08C3 (spell.rs:469): (casterLevel / words.low) * words.extra + words.extra, uncapped.
		return std::max(duration08c3(casterLevel, words), 2);
	}

	int effectStrength(uint16_t casterLevel, const EffectWords &words)
	{
		uint16_t quotient = 1;
		const uint16_t divisor = (words.divisor == 0) ? 1 : words.divisor;
		tryPerLevelQuotient(casterLevel, divisor, &quotient);
		int strength = (static_cast<int>(quotient) * words.perLevel) + words.base;
		if (strength < 1)
		{
			strength = 1;
		}

		if (strength > 100)
		{
			strength = 100;
		}

		return strength;
	}

	void applyHandler(uint16_t handler, ArenaRandom &random, uint16_t casterLevel, const EffectWords &words, uint8_t subKind, uint8_t element, uint8_t attribute, uint16_t spellFlags, int targetLevel, SpellRoll *roll)
	{
		switch (handler)
		{
		case 0x0288:
		{
			uint16_t negated = 0;
			if (!tryNegatedSum(random, casterLevel, words, &negated))
			{
				return;
			}

			roll->healthDelta += static_cast<int16_t>(negated);
			roll->damageElement = element;
			roll->applied = true;
			break;
		}
		case 0x00CC:
			// 2CDD:00CC (spell.rs:572): Cause Disease on success roll (no instant HP loss).
			if (trySpellSuccess(random, casterLevel, words))
			{
				const int dur = std::max(static_cast<int>(words.extra) * static_cast<int>(casterLevel), 1);
				roll->causeDisease = true;
				roll->effectSeconds = std::max(roll->effectSeconds, dur);
			}

			roll->applied = true;
			break;
		case 0x0061:
			// 2CDD:0061 (spell.rs:596): Damage over Time (Poison) using words.low per tick for words.extra * casterLevel (no instant HP loss).
			if (trySpellSuccess(random, casterLevel, words))
			{
				const int dotDamage = std::max(static_cast<int>(words.low), 1);
				const int dotSeconds = std::max(static_cast<int>(words.extra) * static_cast<int>(casterLevel), 1);
				roll->causePoison = true;
				roll->poisonDamagePerSecond = std::max(roll->poisonDamagePerSecond, dotDamage);
				roll->poisonSeconds = std::max(roll->poisonSeconds, dotSeconds);
				roll->effectSeconds = std::max(roll->effectSeconds, dotSeconds);
				roll->damageElement = element;
			}

			roll->applied = true;
			break;
		case 0x00A5:
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->causeParalysis = true;
				roll->effectSeconds = std::max(roll->effectSeconds, effectSeconds(casterLevel, words));
			}

			roll->applied = true;
			break;
		case 0x010C:
			// 2CDD:010C: Curse / Drain (bit 4), lowers INT/WIL/PER/LUK, curable at temple or via 0x0263.
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->causeCurse = true;
				roll->curseAmount = std::max(static_cast<int>(words.low), 5);
				const int dur = std::max(static_cast<int>(words.extra) * static_cast<int>(casterLevel), 30);
				roll->effectSeconds = std::max(roll->effectSeconds, dur);
			}

			roll->applied = true;
			break;
		case 0x01BC:
			roll->absorbGained += strength08b7(casterLevel, words) + static_cast<int>(words.base);
			roll->applied = true;
			break;
		case 0x01D6:
			roll->wallCharges += static_cast<int>(words.base);
			roll->applied = true;
			break;
		case 0x0386:
			roll->wallCharges -= static_cast<int>(words.base);
			roll->applied = true;
			break;
		case 0x01F1:
			roll->floorCharges += static_cast<int>(words.base);
			roll->applied = true;
			break;
		case 0x03A3:
			roll->floorCharges -= static_cast<int>(words.base);
			roll->applied = true;
			break;
		case 0x0154:
		{
			uint16_t negated = 0;
			if (!tryNegatedSum(random, casterLevel, words, &negated))
			{
				return;
			}

			const int damage = -static_cast<int>(static_cast<int16_t>(negated));
			roll->burnPerSecond += std::max(damage, 1);
			roll->burnSeconds = std::max(static_cast<int>(words.extra), 8);
			roll->damageElement = element;
			roll->applied = true;
			break;
		}
		case 0x0180:
		{
			uint16_t negated = 0;
			if (!tryNegatedSum(random, casterLevel, words, &negated))
			{
				return;
			}

			roll->staminaDelta += static_cast<int16_t>(negated);
			roll->applied = true;
			break;
		}
		case 0x019B:
		{
			uint16_t negated = 0;
			if (!tryNegatedSum(random, casterLevel, words, &negated))
			{
				return;
			}

			roll->spellPointDelta += static_cast<int16_t>(negated);
			roll->applied = true;
			break;
		}
		case 0x012F:
			// 2CDD:012F (spell.rs): timed Light flag 0x100 on success roll.
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->light = true;
				roll->lightStrength = std::max(static_cast<int>(words.base), 1);
				roll->effectSeconds = duration08c3(casterLevel, words);
			}
			roll->applied = true;
			break;
		case 0x021C:
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->cureDisease = true;
			}

			roll->applied = true;
			break;
		case 0x022F:
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->curePoison = true;
				roll->cureParalysis = true;
			}

			roll->applied = true;
			break;
		case 0x024E:
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->cureParalysis = true;
			}

			roll->applied = true;
			break;
		case 0x0263:
			if (trySpellSuccess(random, casterLevel, words))
			{
				roll->cureCurse = true;
			}

			roll->applied = true;
			break;
		case 0x0447:
		{
			// 2CDD:0447 (spell.rs:816): subKind order is 0=Fire, 1=Cold, 2=Shock, 3=Magic, 4=Poison;
			// damage element order is 0=Fire, 1=Cold, 2=Poison, 3=Shock, 4=Magic.
			static constexpr int SubKindToDamageElement[5] = { 0, 1, 3, 4, 2 };
			const int resistElement = (subKind < 5) ? SubKindToDamageElement[subKind] : 0;
			const int dur = effectSeconds(casterLevel, words);
			roll->resistPercent[resistElement] = std::max(roll->resistPercent[resistElement], effectStrength(casterLevel, words));
			roll->resistSeconds[resistElement] = std::max(roll->resistSeconds[resistElement], dur);
			roll->effectSeconds = std::max(roll->effectSeconds, dur);
			roll->applied = true;
			break;
		}
		case 0x02F0:
		{
			uint16_t negated = 0;
			if (!tryNegatedSum(random, casterLevel, words, &negated))
			{
				return;
			}

			roll->staminaDelta += static_cast<int16_t>(negated);
			roll->applied = true;
			break;
		}
		case 0x02FC:
		{
			uint16_t negated = 0;
			if (!tryNegatedSum(random, casterLevel, words, &negated))
			{
				return;
			}

			roll->spellPointDelta += static_cast<int16_t>(negated);
			roll->applied = true;
			break;
		}
		case 0x03C1:
			if (tryInstantDeath(random, casterLevel, words))
			{
				roll->kill = true;
			}

			roll->applied = true;
			break;
		case 0x050F:
		{
			uint16_t restored = 0;
			if (!tryHealSum(random, casterLevel, words, &restored))
			{
				return;
			}

			roll->staminaDelta += restored;
			roll->applied = true;
			break;
		}
		case 0x0548:
		{
			uint16_t healed = 0;
			if (!tryHealSum(random, casterLevel, words, &healed))
			{
				return;
			}

			roll->healthDelta += healed;
			roll->applied = true;
			break;
		}
		case 0x0571:
		{
			uint16_t restored = 0;
			if (!tryHealSum(random, casterLevel, words, &restored))
			{
				return;
			}

			roll->spellPointDelta += restored;
			roll->applied = true;
			break;
		}
		case 0x058F:
		{
			uint16_t restored = 0;
			if (!tryHealSum(random, casterLevel, words, &restored))
			{
				return;
			}

			const int attrIndex = attribute & 0x0F;
			if ((attrIndex >= 0) && (attrIndex < 8))
			{
				roll->restoreAttributeAmount[attrIndex] += std::max(static_cast<int>(restored), 1);
			}
			roll->applied = true;
			break;
		}
		case 0x0404:
		case 0x04A6:
		{
			// 2CDD:0404 / 04A6 (spell.rs:795-855): flat attribute points (not percentage), duration words.extra * casterLevel.
			const int delta = (handler == 0x0404) ? -static_cast<int>(static_cast<int16_t>(words.base)) : static_cast<int>(static_cast<int16_t>(words.base));
			const int index = (handler == 0x0404) ? (attribute & 0x0F) : (subKind & 0x0F);
			int seconds = static_cast<int>(words.extra) * static_cast<int>(casterLevel);
			if (seconds < 1)
			{
				seconds = std::max(static_cast<int>(casterLevel) * 4, 8);
			}

			if ((index >= 0) && (index < 8))
			{
				roll->attributeDelta[index] += delta;
				roll->attributeSeconds[index] = std::max(roll->attributeSeconds[index], seconds);
			}
			roll->effectSeconds = std::max(roll->effectSeconds, seconds);
			roll->applied = true;
			break;
		}
		case 0x030F:
		{
			const int chance = strength08b7(casterLevel, words) + static_cast<int>(words.base);
			const int percent = random.next() % 100;
			roll->applied = true;
			if (percent > chance)
			{
				roll->failed = true;
				break;
			}

			roll->sanctuary = true;
			roll->effectSeconds = duration08c3(casterLevel, words);
			roll->chancePercent = chance;
			break;
		}
		case 0x0713:
			roll->invisible = true;
			roll->effectSeconds = std::max(strength08b7(casterLevel, words) + static_cast<int>(words.base), 1);
			roll->applied = true;
			break;
		case 0x0723:
			roll->levitate = true;
			roll->effectSeconds = std::max(strength08b7(casterLevel, words) + static_cast<int>(words.base), 1);
			roll->applied = true;
			break;
		case 0x075A:
			roll->light = true;
			roll->lightMissile = (spellFlags & 0x80) != 0;
			roll->lightStrength = std::max(static_cast<int>(words.base), 1);
			roll->effectSeconds = std::max(static_cast<int>(words.extra) * static_cast<int>(casterLevel), 1);
			roll->applied = true;
			break;
		case 0x078C:
			roll->lockSpell = true;
			roll->doorSpellLevel = casterLevel;
			roll->applied = true;
			break;
		case 0x0793:
			roll->openSpell = true;
			roll->openPower = std::max(strength08b7(casterLevel, words) + static_cast<int>(words.base), 1);
			roll->doorSpellLevel = casterLevel;
			roll->applied = true;
			break;
		case 0x07A3:
		{
			int period = static_cast<int>(words.perLevel);
			if (period < 1)
			{
				period = 1;
			}

			int seconds = static_cast<int>(words.divisor) * static_cast<int>(casterLevel);
			if (seconds < period)
			{
				seconds = period;
			}

			if (seconds > 120)
			{
				seconds = 120;
			}

			roll->regen = true;
			roll->regenAmount = static_cast<int16_t>(words.base);
			roll->regenPeriod = period;
			roll->effectSeconds = seconds;
			roll->applied = true;
			break;
		}
		case 0x05F7:
		{
			// 2CDD:05F7 (spell.rs): Transfer Health (8), Fatigue (10), or Spell Points (12 = 0xC) via bp = (attr * 2) + 8.
			const int amount = std::max(static_cast<int>(words.base), 1);
			const int transferKind = ((attribute & 0x0F) * 2) + 8;
			if (transferKind == 8)
			{
				roll->leechAttribute = 8;
				roll->leechAmount = amount;
				roll->healthDelta -= amount;
				roll->damageElement = 4;
			}
			else if (transferKind == 12)
			{
				roll->leechAttribute = 12;
				roll->leechAmount = amount;
			}
			else
			{
				roll->leechAttribute = 10;
				roll->leechAmount = amount;
			}
			roll->applied = true;
			break;
		}
		case 0x0604:
		{
			// 2CDD:0604 (spell.rs): Transfer Attribute (0..7).
			const int amount = std::max(static_cast<int>(words.base), 1);
			roll->leechAttribute = std::clamp(static_cast<int>(attribute & 0x0F), 0, 7);
			roll->leechAmount = amount;
			roll->effectSeconds = std::max(static_cast<int>(words.extra) * static_cast<int>(casterLevel), 8);
			roll->applied = true;
			break;
		}
		case 0x07DB:
		{
			// 2CDD:07DB (spell.rs): chance = h08b7 + 5 * (casterLevel - targetLevelByte).
			const int levelDiff = static_cast<int>(casterLevel) - targetLevel;
			const int chance = strength08b7(casterLevel, words) + (levelDiff * 5);
			const int percent = random.next() % 100;
			roll->applied = true;
			roll->chancePercent = chance;
			if (percent > chance)
			{
				roll->failed = true;
				break;
			}

			roll->silence = true;
			roll->effectSeconds = duration08c3(casterLevel, words);
			break;
		}
		case 0x0822:
			roll->spellAbsorbChance = true;
			roll->chancePercent = strength08b7(casterLevel, words) + static_cast<int>(words.base);
			roll->effectSeconds = duration08c3(casterLevel, words);
			roll->applied = true;
			break;
		case 0x0841:
			roll->reflect = true;
			roll->chancePercent = strength08b7(casterLevel, words) + static_cast<int>(words.base);
			roll->effectSeconds = duration08c3(casterLevel, words);
			roll->applied = true;
			break;
		case 0x0863:
			roll->resistSpells = true;
			roll->chancePercent = strength08b7(casterLevel, words) + static_cast<int>(words.base);
			roll->effectSeconds = duration08c3(casterLevel, words);
			roll->applied = true;
			break;
		default:
			if ((handler != 0) && !isNoOpHandler(handler))
			{
				roll->unimplemented = true;
			}
			break;
		}
	}

	SpellRoll rollSpell(const ArenaTypes::SpellData &spell, int playerLevel, ArenaRandom &random, int targetLevel = 0)
	{
		SpellRoll roll;
		const ExeDataSpells &tables = BinaryAssetLibrary::getInstance().getExeData().spells;
		if (!tables.handlersValid)
		{
			roll.unimplemented = true;
			return roll;
		}

		const uint16_t casterLevel = casterLevelFromPlayer(playerLevel);
		for (int effectIndex = 0; effectIndex < static_cast<int>(spell.effects.size()); effectIndex++)
		{
			const uint8_t kind = spell.effects[effectIndex];
			if (kind >= ExeDataSpells::KindCount)
			{
				continue;
			}

			const uint8_t subKind = spell.subEffects[effectIndex];
			const EffectWords words = getEffectWords(spell, effectIndex);
			if (kind == 6)
			{
				const int count = std::max(static_cast<int>(words.base), 1);
				if (subKind == 0)
				{
					roll.wallCharges -= count;
				}
				else
				{
					roll.floorCharges -= count;
				}

				roll.applied = true;
				continue;
			}

			const uint16_t handler = resolveHandler(tables, kind, subKind);
			applyHandler(handler, random, casterLevel, words, spell.subEffects[effectIndex], spell.element, spell.affectedAttributes[effectIndex], spell.flags, targetLevel, &roll);
		}

		return roll;
	}

	const ArenaTypes::SpellData *tryGetStandardSpell(int spellIndex)
	{
		if ((spellIndex < 0) || (spellIndex >= Player::StandardSpellCount))
		{
			return nullptr;
		}

		const ArenaTypes::Spellsg &spells = BinaryAssetLibrary::getInstance().getStandardSpells();
		return &spells[spellIndex];
	}

	bool playerKnowsSpell(const Player &player, int spellIndex)
	{
		if (spellIndex < 0)
		{
			return false;
		}

		if (spellIndex < Player::StandardSpellCount)
		{
			return player.knownSpells[spellIndex];
		}

		const int slot = spellIndex - Player::StandardSpellCount;
		return (slot < Player::CustomSpellCount) && player.customSpellKnown[slot];
	}

	const ArenaTypes::SpellData *tryGetSpell(const Player &player, int spellIndex)
	{
		if (spellIndex >= Player::StandardSpellCount)
		{
			const int slot = spellIndex - Player::StandardSpellCount;
			if ((slot < 0) || (slot >= Player::CustomSpellCount) || !player.customSpellKnown[slot])
			{
				return nullptr;
			}

			return &player.customSpells[slot];
		}

		return tryGetStandardSpell(spellIndex);
	}

	int findNextKnownSpell(const Player &player, int startIndex)
	{
		const int spellCount = Player::StandardSpellCount + Player::CustomSpellCount;
		for (int step = 1; step <= spellCount; step++)
		{
			int index = startIndex + step;
			if (index >= spellCount)
			{
				index -= spellCount;
			}

			if (playerKnowsSpell(player, index))
			{
				return index;
			}
		}

		return -1;
	}

	std::string makeSpellLabel(const ArenaTypes::SpellData &spell, int playerLevel)
	{
		const std::string name = getSpellName(spell);
		const int cost = getSpellPointCost(spell, playerLevel);
		return name + " (" + std::to_string(cost) + " spell points)";
	}

	void launchLightBall(Game &game, int strength)
	{
		Player &player = game.player;
		const WorldDouble3 position = player.getEyePosition() - Double3(0.0, 0.20, 0.0);
		Double3 direction = player.forward;
		if (!game.options.getGraphics_ModernInterface())
		{
			const Int2 mousePosition = game.inputManager.getMousePosition();
			direction = GameWorldUiModel::screenToWorldRayDirection(game, mousePosition);
		}

		if (direction.lengthSquared() < Constants::Epsilon)
		{
			direction = Double3::UnitZ;
		}

		direction = direction.normalized();
		// 29CF:0270: Wanderlight uses flat 0x16 = 0x0C + 0x0A (SpellProjectile visual index 10).
		constexpr int wanderlightVisualIndex = 0x16 - 0x0C;
		EntityInitInfo projectile = CombatLogic::getSpellProjectileEntityInitInfo(-1, wanderlightVisualIndex, position, direction);
		const int radiusUnits = (std::max(strength, 0) << 8) + 0x64;
		projectile.lightBallRadius = static_cast<double>(radiusUnits) / MIFUtils::ARENA_UNITS;
		projectile.lightBallSeconds = 30.0 / 18.2;
		if (projectile.defID >= 0)
		{
			game.gameState.queueEntityInstantiate(projectile);
		}
	}

	void applyRollToPlayer(Game &game, SpellRoll &roll, bool checkDefense = true, int incomingSpellCost = 0, int incomingCasterLevel = 1)
	{
		static_cast<void>(incomingCasterLevel);
		Player &player = game.player;
		bool anyAttributeDrain = false;
		for (int i = 0; i < 8; i++)
		{
			if (roll.attributeDelta[i] < 0)
			{
				anyAttributeDrain = true;
				break;
			}
		}

		const bool harmful = roll.kill || (roll.healthDelta < 0) || roll.causeDisease || roll.causePoison ||
			roll.causeParalysis || roll.causeCurse || roll.silence || anyAttributeDrain || (roll.burnPerSecond > 0);
		if (harmful && checkDefense)
		{
			// 2CDD:0A11 / effects.rs:977: Sorcerer (0x23 / !canRecoverSpellPoints) innate spell absorption.
			const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
			if (!charClassDef.canRecoverSpellPoints && charClassDef.castsMagic)
			{
				const int intel256 = (player.getAttributeCurrent(1) * 256) / 100;
				const int wil256 = (player.getAttributeCurrent(2) * 256) / 100;
				const int limit = std::min((intel256 + wil256) >> 1, 0xC0);
				if (static_cast<int>(game.arenaRandom.next() & 0xFF) < limit)
				{
					roll.defense = PlayerEffectsState::IncomingSpellDefense::Absorbed;
				}
			}

			if (roll.defense == PlayerEffectsState::IncomingSpellDefense::None)
			{
				roll.defense = player.effectsState.rollIncomingSpellDefense(game.arenaRandom);
			}

			if (roll.defense != PlayerEffectsState::IncomingSpellDefense::None)
			{
				if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Absorbed)
				{
					// effects.rs:981-982: divide spell base cost by player's own level (LEVEL + 1), not the enemy caster's level.
					const int gained = (incomingSpellCost > 0) ? std::max(incomingSpellCost / std::max(player.level, 1), 1) : 10;
					player.currentSpellPoints = std::min(player.currentSpellPoints + static_cast<double>(gained), player.maxSpellPoints);
				}

				roll.kill = false;
				roll.healthDelta = 0;
				roll.causeDisease = false;
				roll.causePoison = false;
				roll.poisonDamagePerSecond = 0;
				roll.causeParalysis = false;
				roll.causeCurse = false;
				roll.silence = false;
				roll.burnPerSecond = 0;
				std::fill(std::begin(roll.attributeDelta), std::end(roll.attributeDelta), 0);
				return;
			}
		}

		// 2CDD:0061 / 00A5 (spell.rs): innate player immunities to Poison (Barbarian 0x0F) and Paralysis (High Elf race 4, Knight 0x11).
		const CharacterClassDefinition &playerClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		const CharacterRaceDefinition &playerRaceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
		// 2CDD:0061 / 00A5 (spell.rs:597, 614): Resist Poison flag (0x40, resistSeconds[2] > 0) or Barbarian (0x0F) blocks poison DoT;
		// High Elf (race 4) or Knight (0x11) blocks paralysis.
		if ((playerClassDef.originalClassIndex == 0x0F) || (player.effectsState.resistSeconds[2] > 0.0))
		{
			roll.causePoison = false;
		}
		if ((playerRaceDef.originalRaceIndex == 4) || (playerClassDef.originalClassIndex == 0x11))
		{
			roll.causeParalysis = false;
		}

		// 29CF:0B35: Willpower / 26 reduction + racial elemental resistances (Nord vs Cold, Breton vs Magic) before shield/spell resistance.
		int incomingHealthDelta = roll.healthDelta;
		if ((incomingHealthDelta < 0) && (roll.damageElement == 2) && (playerClassDef.originalClassIndex == 0x0F))
		{
			incomingHealthDelta = 0; // Barbarian immune to poison damage
		}
		if (incomingHealthDelta < 0)
		{
			const int wil256 = ArenaStatUtils::scale100To256(player.getAttributeCurrent(2));
			const int wilReduction = wil256 / 26;
			incomingHealthDelta = std::min(incomingHealthDelta + wilReduction, 0);

			if ((incomingHealthDelta < 0) && (roll.damageElement >= 0) && (roll.damageElement < 5))
			{
				const bool racialResist =
					((playerRaceDef.originalRaceIndex == 2) && (roll.damageElement == 1)) || // Nord vs Cold
					((playerRaceDef.originalRaceIndex == 0) && (roll.damageElement == 4));   // Breton vs Magic
				if (racialResist)
				{
					const int resistRoll = static_cast<int>(game.arenaRandom.next() % 100);
					incomingHealthDelta = (resistRoll < 50) ? (incomingHealthDelta / 2) : 0;
				}
			}
		}

		int healthDelta = player.effectsState.mitigateSpellDamage(incomingHealthDelta, roll.damageElement, game.arenaRandom);
		const bool kill = roll.kill;
		if (roll.causeDisease)
		{
			// 2CDD:00CC (spell.rs:580): authentic disease IDs are 10..23 (0x0A..0x17) with timed vs permanent duration.
			const int diseaseID = 10 + (game.arenaRandom.next() % 14);
			double diseaseSeconds = 0.0;
			ArenaEntityUtils::causeDisease(diseaseID, game.arenaRandom, BinaryAssetLibrary::getInstance().getExeData(), &diseaseSeconds);
			player.effectsState.applyDisease(diseaseID, diseaseSeconds);
		}

		if (roll.causePoison)
		{
			const int dot = std::max(roll.poisonDamagePerSecond, 1);
			const int dotDur = std::max(roll.poisonSeconds, 1);
			player.effectsState.applyPoison(dot, dotDur);
		}

		if (roll.causeParalysis)
		{
			player.effectsState.applyParalysis(roll.effectSeconds);
		}

		if (roll.causeCurse)
		{
			player.effectsState.applyCurse(roll.curseAmount, roll.effectSeconds);
		}

		if (roll.cureDisease)
		{
			player.effectsState.cureDisease();
		}

		if (roll.curePoison)
		{
			player.effectsState.curePoison();
		}

		if (roll.cureParalysis)
		{
			player.effectsState.cureParalysis();
		}

		if (roll.cureCurse)
		{
			player.effectsState.cureCurse();
		}

		for (int i = 0; i < 8; i++)
		{
			if (roll.restoreAttributeAmount[i] > 0)
			{
				player.effectsState.restoreAttribute(i, roll.restoreAttributeAmount[i]);
			}
		}

		if (roll.absorbGained > 0)
		{
			player.effectsState.addSpellAbsorb(roll.absorbGained);
		}

		for (int elem = 0; elem < 5; elem++)
		{
			if (roll.resistPercent[elem] > 0)
			{
				player.effectsState.applyResistance(elem, roll.resistPercent[elem], std::max(roll.resistSeconds[elem], 1));
			}
		}

		const double seconds = static_cast<double>(std::max(roll.effectSeconds, 1));
		if (roll.invisible)
		{
			player.effectsState.applyTimedFlag(&player.effectsState.invisibleSeconds, seconds);
		}

		if (roll.sanctuary)
		{
			player.effectsState.applyTimedFlag(&player.effectsState.sanctuarySeconds, seconds);
		}

		if (roll.silence)
		{
			player.effectsState.applyTimedFlag(&player.effectsState.silenceSeconds, seconds);
		}

		if (roll.levitate)
		{
			player.effectsState.applyTimedFlag(&player.effectsState.levitateSeconds, seconds);
		}

		if (roll.light && roll.lightMissile)
		{
			launchLightBall(game, roll.lightStrength);
		}
		else if (roll.light)
		{
			player.effectsState.applyLight(roll.lightStrength, seconds);
		}

		if (roll.spellAbsorbChance)
		{
			player.effectsState.applySpellChance(&player.effectsState.spellAbsorbSeconds, &player.effectsState.spellAbsorbPercent, roll.chancePercent, seconds);
		}

		if (roll.reflect)
		{
			player.effectsState.applySpellChance(&player.effectsState.reflectSeconds, &player.effectsState.reflectPercent, roll.chancePercent, seconds);
		}

		if (roll.resistSpells)
		{
			player.effectsState.applySpellChance(&player.effectsState.resistSpellSeconds, &player.effectsState.resistSpellPercent, roll.chancePercent, seconds);
		}

		for (int i = 0; i < 8; i++)
		{
			if (roll.attributeDelta[i] != 0)
			{
				const double attrSeconds = static_cast<double>(std::max(roll.attributeSeconds[i], 1));
				player.effectsState.applyAttributeBonus(i, roll.attributeDelta[i], attrSeconds);
			}
		}

		if (roll.openSpell)
		{
			player.effectsState.armOpenSpell(roll.openPower, roll.doorSpellLevel);
		}

		if (roll.lockSpell)
		{
			player.effectsState.armLockSpell(roll.doorSpellLevel);
		}

		if ((roll.wallCharges != 0) || (roll.floorCharges != 0))
		{
			if (game.gameState.getActiveMapType() == MapType::City)
			{
				roll.failed = true;
				roll.wallCharges = 0;
				roll.floorCharges = 0;
			}
			else
			{
				player.effectsState.wallSpellCharges += roll.wallCharges;
				player.effectsState.floorSpellCharges += roll.floorCharges;
			}
		}

		if (roll.burnPerSecond > 0)
		{
			player.effectsState.applyRegen(-roll.burnPerSecond, 1.0, roll.burnSeconds);
		}

		if ((roll.leechAttribute >= 0) && (roll.leechAttribute < 8) && (roll.leechAmount > 0))
		{
			player.effectsState.applyAttributeBonus(roll.leechAttribute, roll.leechAmount, std::max(roll.effectSeconds, 8));
		}

		if (roll.regen)
		{
			player.effectsState.applyRegen(roll.regenAmount, roll.regenPeriod, seconds);
		}

		const double previousHealth = player.currentHealth;
		if (kill)
		{
			player.currentHealth = 0.0;
		}
		else
		{
			player.currentHealth = std::clamp(player.currentHealth + static_cast<double>(healthDelta), 0.0, player.maxHealth);
		}

		player.currentSpellPoints = std::clamp(player.currentSpellPoints + static_cast<double>(roll.spellPointDelta), 0.0, player.maxSpellPoints);
		player.currentStamina = std::clamp(player.currentStamina + static_cast<double>(roll.staminaDelta), 0.0, player.maxStamina);

		if (healthDelta < 0)
		{
			GameWorldUI::showPlayerHurt();
		}

		if ((previousHealth > 0.0) && (player.currentHealth == 0.0))
		{
			GameWorldUiController::onHealthDepleted(game);
		}
	}

	void applyRollToEntity(Game &game, EntityInstanceID entityInstID, int spellIndex, const SpellRoll &roll)
	{
		EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
		const EntityInstance *entityInstPtr = entityChunkManager.entities.tryGet(entityInstID);
		if (entityInstPtr == nullptr)
		{
			return;
		}
		const EntityInstance &entityInst = *entityInstPtr;

		if (entityInst.canBeKilledInCombat())
		{
			EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
			if (roll.causeParalysis)
			{
				const double dur = static_cast<double>(std::max(roll.effectSeconds, 2));
				combatState.paralysisSecondsRemaining = std::max(combatState.paralysisSecondsRemaining, dur);
			}

			if (roll.silence)
			{
				const double dur = static_cast<double>(std::max(roll.effectSeconds, 4));
				combatState.silenceSecondsRemaining = std::max(combatState.silenceSecondsRemaining, dur);
			}

			if ((roll.leechAttribute >= 0) && (roll.leechAttribute < 8) && (roll.leechAmount > 0))
			{
				const double dur = static_cast<double>(std::max(roll.effectSeconds, 8));
				combatState.strengthDrainAmount = std::max(combatState.strengthDrainAmount, roll.leechAmount);
				combatState.strengthDrainSecondsRemaining = std::max(combatState.strengthDrainSecondsRemaining, dur);
			}

			if (roll.attributeDelta[0] < 0)
			{
				const double dur = static_cast<double>(std::max(roll.attributeSeconds[0], 8));
				combatState.strengthDrainAmount = std::max(combatState.strengthDrainAmount, -roll.attributeDelta[0]);
				combatState.strengthDrainSecondsRemaining = std::max(combatState.strengthDrainSecondsRemaining, dur);
			}
		}

		if ((roll.causeParalysis || roll.silence) && (entityInst.behaviorStateID >= 0))
		{
			EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst.behaviorStateID);
			if (behaviorState.isCreature() || behaviorState.isHumanEnemy())
			{
				if (roll.causeParalysis)
				{
					behaviorState.enemy.secondsTillNextAttack = std::max(behaviorState.enemy.secondsTillNextAttack, static_cast<double>(std::max(roll.effectSeconds, 1)));
				}
			}
		}

		if (!entityInst.canBeKilledInCombat())
		{
			return;
		}

		if (roll.burnPerSecond > 0)
		{
			EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
			combatState.burnDamagePerSecond = std::max(combatState.burnDamagePerSecond, roll.burnPerSecond);
			combatState.burnSecondsRemaining = std::max(combatState.burnSecondsRemaining, static_cast<double>(roll.burnSeconds));
		}

		if (roll.causePoison && (roll.poisonDamagePerSecond > 0))
		{
			EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
			combatState.burnDamagePerSecond = std::max(combatState.burnDamagePerSecond, roll.poisonDamagePerSecond);
			combatState.burnSecondsRemaining = std::max(combatState.burnSecondsRemaining, static_cast<double>(std::max(roll.poisonSeconds, 1)));
		}

		if (roll.kill || (roll.healthDelta < 0))
		{
			int effectiveDelta = roll.healthDelta;
			if (!roll.kill && (effectiveDelta < 0))
			{
				const EntityDefinition &targetDef = entityChunkManager.getEntityDef(entityInst.defID);
				if ((targetDef.type == EntityDefinitionType::Enemy) && (targetDef.enemy.type == EnemyEntityDefinitionType::Creature))
				{
					const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
					const int creatureIndex = static_cast<int>(targetDef.enemy.creatureDefID);
					if ((creatureIndex >= 0) && (creatureIndex < static_cast<int>(std::size(exeData.entities.creatureAttributes))))
					{
						const int wilReduction = static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][2]) / 26;
						effectiveDelta = std::min(effectiveDelta + wilReduction, 0);
					}

					// 29CF:0B35: creature elemental weaknesses, resistances, and absorption (1-based creature ID).
					const int creatureID = creatureIndex + 1;
					const int elem = roll.damageElement;
					if ((creatureID == 0x11) && (elem == 0))
					{
						effectiveDelta *= 2; // Ice Golem takes double from Fire
					}
					else if (((creatureID == 0x12) || (creatureID == 0x13)) && (elem >= 0) && (elem <= 1))
					{
						effectiveDelta /= 2; // Stone/Iron Golem resist Fire & Cold
					}
					else if ((creatureID == 0x12) && (elem == 3))
					{
						effectiveDelta *= 2; // Stone Golem takes double from Shock
					}
					else if ((creatureID == 0x13) && (elem == 3))
					{
						effectiveDelta = -effectiveDelta; // Iron Golem heals from Shock!
					}
				}
			}

			if (!roll.kill && (effectiveDelta > 0))
			{
				EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
				combatState.health = std::min(combatState.health + static_cast<double>(effectiveDelta), static_cast<double>(std::max(combatState.maxHealth, 1)));
				return;
			}

			if (!roll.kill && (effectiveDelta == 0))
			{
				return;
			}

			const int damage = roll.kill ? 100000 : -effectiveDelta;
			CombatLogic::onEntityHitByPlayer(entityInstID, CombatResultSourceType::PlayerSpellProjectile, -1, game, damage, spellIndex);
			return;
		}

		if (roll.healthDelta > 0)
		{
			EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
			combatState.health += roll.healthDelta;
		}
	}

	std::string makeCastMessage(const std::string &name, const SpellRoll &roll, bool ranEffects)
	{
		std::string text = "Cast " + name + ".";
		if (!ranEffects)
		{
			return text;
		}

		if (roll.healthDelta > 0)
		{
			text += " Restored " + std::to_string(roll.healthDelta) + " health.";
		}
		else if (roll.healthDelta < 0)
		{
			text += " Lost " + std::to_string(-roll.healthDelta) + " health.";
		}

		if (roll.spellPointDelta > 0)
		{
			text += " Restored " + std::to_string(roll.spellPointDelta) + " spell points.";
		}
		else if (roll.spellPointDelta < 0)
		{
			text += " Lost " + std::to_string(-roll.spellPointDelta) + " spell points.";
		}

		if (roll.causeDisease)
		{
			text += " Diseased.";
		}

		if (roll.causePoison)
		{
			text += " Poisoned.";
		}

		if (roll.causeParalysis)
		{
			text += " Paralyzed.";
		}

		if (roll.causeCurse)
		{
			text += " Cursed.";
		}

		if (roll.cureDisease)
		{
			text += " Disease cured.";
		}

		if (roll.curePoison)
		{
			text += " Poison cured.";
		}

		if (roll.cureParalysis)
		{
			text += " Freed.";
		}

		if (roll.cureCurse)
		{
			text += " Curse cured.";
		}

		if (roll.absorbGained > 0)
		{
			text += " Shield " + std::to_string(roll.absorbGained) + ".";
		}

		bool anyResist = false;
		for (int elem = 0; elem < 5; elem++)
		{
			if (roll.resistPercent[elem] > 0)
			{
				anyResist = true;
				break;
			}
		}
		if (anyResist)
		{
			text += " Resisted.";
		}

		if (roll.failed)
		{
			text += " The spell failed.";
		}

		if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Resisted)
		{
			text += " Resisted the spell.";
		}
		else if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Absorbed)
		{
			text += " Absorbed the spell.";
		}
		else if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Reflected)
		{
			text += " Reflected the spell.";
		}

		if (roll.invisible)
		{
			text += " Invisible for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.sanctuary)
		{
			text += " Sanctuary for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.silence)
		{
			text += " Silenced for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.levitate)
		{
			text += " Levitating for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.light)
		{
			text += roll.lightMissile ? " A ball of light." : " Light for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		for (int i = 0; i < 8; i++)
		{
			if (roll.attributeDelta[i] != 0)
			{
				const std::string sign = (roll.attributeDelta[i] > 0) ? "+" : "";
				text += " Attribute " + sign + std::to_string(roll.attributeDelta[i]) + " for " + std::to_string(std::max(roll.attributeSeconds[i], 1)) + " seconds.";
				break;
			}
		}

		if (roll.spellAbsorbChance)
		{
			text += " Absorbs spells (" + std::to_string(roll.chancePercent) + "%) for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.reflect)
		{
			text += " Reflects spells (" + std::to_string(roll.chancePercent) + "%) for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.resistSpells)
		{
			text += " Resists spells (" + std::to_string(roll.chancePercent) + "%) for " + std::to_string(roll.effectSeconds) + " seconds.";
		}

		if (roll.wallCharges > 0)
		{
			text += " Create walls: " + std::to_string(roll.wallCharges) + ". Click an open square.";
		}
		else if (roll.wallCharges < 0)
		{
			text += " Destroy walls: " + std::to_string(-roll.wallCharges) + ". Click a wall.";
		}

		if (roll.floorCharges < 0)
		{
			text += " Create pits: " + std::to_string(-roll.floorCharges) + ". Click a floor.";
		}
		else if (roll.floorCharges > 0)
		{
			text += " Fill pits: " + std::to_string(roll.floorCharges) + ". Click a pit.";
		}

		if (roll.burnPerSecond > 0)
		{
			text += " Burning for " + std::to_string(roll.burnSeconds) + " seconds.";
		}

		if (roll.leechAttribute == 8)
		{
			text += " Stole " + std::to_string(roll.leechAmount) + " health.";
		}
		else if (roll.leechAttribute == 10)
		{
			text += " Stole " + std::to_string(roll.leechAmount) + " fatigue.";
		}
		else if (roll.leechAttribute == 12)
		{
			text += " Stole " + std::to_string(roll.leechAmount) + " spell points.";
		}
		else if (roll.leechAttribute >= 0)
		{
			text += " Leeched attribute.";
		}

		if (roll.openSpell)
		{
			text += " Open is ready. Click a locked door.";
		}

		if (roll.lockSpell)
		{
			text += " Wizard Lock is ready. Click an open door.";
		}

		if (roll.regen)
		{
			text += " " + std::to_string(roll.regenAmount) + " health every " + std::to_string(roll.regenPeriod) + " seconds.";
		}

		if (roll.unimplemented && !roll.applied && !roll.kill)
		{
			text += " Its effect is not in the game yet.";
		}

		return text;
	}

	int gPendingAimSpellIndex = -1;
	int gPendingAimCost = 0;
	int gPendingAimCasterLevel = 0;
	bool gPendingAimIgnorePress = false;

	void refundPendingAimedSpell(Game &game)
	{
		if (gPendingAimSpellIndex < 0)
		{
			return;
		}

		Player &player = game.player;
		player.currentSpellPoints = std::min(player.currentSpellPoints + static_cast<double>(gPendingAimCost), player.maxSpellPoints);
		gPendingAimSpellIndex = -1;
		gPendingAimCost = 0;
		gPendingAimCasterLevel = 0;
		gPendingAimIgnorePress = false;
	}

	int getEntityTargetLevelByte(const Game &game, EntityInstanceID entityInstID)
	{
		const EntityChunkManager &ecm = game.sceneManager.entityChunkManager;
		const EntityInstance *inst = ecm.entities.tryGet(entityInstID);
		if ((inst != nullptr) && (inst->combatStateID >= 0))
		{
			return std::max(ecm.combatStates.get(inst->combatStateID).level - 1, 0);
		}

		return 0;
	}

	bool isEntitySpellcaster(const Game &game, EntityInstanceID entityInstID)
	{
		const EntityChunkManager &ecm = game.sceneManager.entityChunkManager;
		const EntityInstance *inst = ecm.entities.tryGet(entityInstID);
		if (inst == nullptr)
		{
			return false;
		}

		const EntityDefinition &def = ecm.getEntityDef(inst->defID);
		if ((def.type == EntityDefinitionType::Enemy) && (def.enemy.type == EnemyEntityDefinitionType::Human))
		{
			const CharacterClassDefinition &classDef = CharacterClassLibrary::getInstance().getDefinition(def.enemy.human.charClassDefID);
			return classDef.castsMagic;
		}

		return false;
	}

	void applyTransferToPlayer(Game &game, EntityInstanceID targetEntityInstID, const SpellRoll &roll)
	{
		Player &player = game.player;
		if (roll.leechAttribute == 8)
		{
			player.currentHealth = std::min(player.currentHealth + static_cast<double>(roll.leechAmount), player.maxHealth);
		}
		else if (roll.leechAttribute == 10)
		{
			player.currentStamina = std::min(player.currentStamina + static_cast<double>(roll.leechAmount), player.maxStamina);
		}
		else if (roll.leechAttribute == 12)
		{
			if (isEntitySpellcaster(game, targetEntityInstID))
			{
				player.currentSpellPoints = std::min(player.currentSpellPoints + static_cast<double>(roll.leechAmount), player.maxSpellPoints);
			}
		}
		else if ((roll.leechAttribute >= 0) && (roll.leechAttribute < 8))
		{
			player.effectsState.applyAttributeBonus(roll.leechAttribute, roll.leechAmount, std::max(roll.effectSeconds, 8));
		}
	}

	bool launchAimedSpell(Game &game, int spellIndex, const Int2 &viewPoint, int casterLevel)
	{
		Player &player = game.player;
		const WorldDouble3 spellProjectilePosition = player.getEyePosition() - Double3(0.0, 0.20, 0.0);
		const Double3 projectileDirection = GameWorldUiModel::screenToWorldRayDirection(game, viewPoint);

		const ArenaTypes::SpellData *spell = tryGetSpell(player, spellIndex);
		const int element = (spell != nullptr) ? spell->element : 0;
		const int visualIndex = SpellCast::visualIndex(element, game.arenaRandom);
		EntityInitInfo spellProjectileEntityInitInfo = CombatLogic::getSpellProjectileEntityInitInfo(
			spellIndex, visualIndex, spellProjectilePosition, projectileDirection);
		if (spellProjectileEntityInitInfo.defID < 0)
		{
			return false;
		}

		spellProjectileEntityInitInfo.casterLevel = std::max(casterLevel, 1);
		game.gameState.queueEntityInstantiate(spellProjectileEntityInitInfo);

		// 29CF:00FA (cast.rs:91): casting targeted spells on city streets may summon guards.
		if (game.gameState.getActiveMapType() == MapType::City)
		{
			game.gameState.queueCityGuardEncounter(game, true);
		}

		return true;
	}

	void ignorePlayerHarm(Game &game, SpellRoll *roll)
	{
		if (!game.options.getMisc_ImmuneToDamage())
		{
			return;
		}

		if (roll->healthDelta < 0)
		{
			roll->healthDelta = 0;
		}

		roll->kill = false;
	}
}

namespace SpellCast
{
	void learnStartingSpells(Player &player)
	{
		std::fill(std::begin(player.knownSpells), std::end(player.knownSpells), false);
		player.selectedSpellIndex = -1;

		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		if (!charClassDef.castsMagic)
		{
			return;
		}

		const ArenaTypes::Spellsg &spells = BinaryAssetLibrary::getInstance().getStandardSpells();
		// 1194:2D28: a spellcaster starts with standard spells 0x3D and 0x3E.
		constexpr int starterSpellCount = 2;
		constexpr int starterSpells[starterSpellCount] = { 0x3D, 0x3E };
		for (int i = 0; i < starterSpellCount; i++)
		{
			const int spellIndex = starterSpells[i];
			const ArenaTypes::SpellData &spell = spells[spellIndex];
			if (getSpellName(spell).empty() || !hasActiveEffect(spell))
			{
				continue;
			}

			player.knownSpells[spellIndex] = true;
			if (player.selectedSpellIndex < 0)
			{
				player.selectedSpellIndex = spellIndex;
			}
		}

		if (player.selectedSpellIndex >= 0)
		{
			return;
		}

		for (int i = 0; i < Player::StandardSpellCount; i++)
		{
			const ArenaTypes::SpellData &spell = spells[i];
			if (getSpellName(spell).empty() || !hasActiveEffect(spell))
			{
				continue;
			}

			player.knownSpells[i] = true;
			player.selectedSpellIndex = i;
			break;
		}
	}

	void learnAllStandardSpells(Player &player)
	{
		const ArenaTypes::Spellsg &spells = BinaryAssetLibrary::getInstance().getStandardSpells();
		for (int i = 0; i < Player::StandardSpellCount; i++)
		{
			const ArenaTypes::SpellData &spell = spells[i];
			if (getSpellName(spell).empty() || !hasActiveEffect(spell))
			{
				continue;
			}

			player.knownSpells[i] = true;
			if (player.selectedSpellIndex < 0)
			{
				player.selectedSpellIndex = i;
			}
		}
	}

	void applySpellHit(Game &game, int spellIndex, int targetEntityInstID, int casterLevel)
	{
		const ArenaTypes::SpellData *spell = tryGetSpell(game.player, spellIndex);
		if (spell == nullptr)
		{
			return;
		}

		const int effectiveCasterLevel = (casterLevel > 0) ? casterLevel : game.player.level;
		const int targetLevelByte = getEntityTargetLevelByte(game, targetEntityInstID);
		SpellRoll roll = rollSpell(*spell, effectiveCasterLevel, game.arenaRandom, targetLevelByte);
		applyRollToEntity(game, targetEntityInstID, spellIndex, roll);
		applyTransferToPlayer(game, targetEntityInstID, roll);
		if (roll.leechAttribute == 8)
		{
			GameWorldUI::setActionText(("Stole " + std::to_string(roll.leechAmount) + " health.").c_str());
		}
		else if (roll.leechAttribute == 10)
		{
			GameWorldUI::setActionText(("Stole " + std::to_string(roll.leechAmount) + " fatigue.").c_str());
		}
		else if (roll.leechAttribute == 12)
		{
			if (isEntitySpellcaster(game, targetEntityInstID))
			{
				GameWorldUI::setActionText(("Stole " + std::to_string(roll.leechAmount) + " spell points.").c_str());
			}
			else
			{
				GameWorldUI::setActionText("Spell failed.");
			}
		}
		else if ((roll.leechAttribute >= 0) && (roll.leechAttribute < 8))
		{
			GameWorldUI::setActionText("Leeched attribute.");
		}
	}

	void applyEnemySpellHit(Game &game, int spellIndex, int casterLevel, int casterEntityInstID)
	{
		const ArenaTypes::SpellData *spell = tryGetStandardSpell(spellIndex);
		if (spell == nullptr)
		{
			return;
		}

		const int targetLevelByte = std::max(game.player.level - 1, 0);
		SpellRoll roll = rollSpell(*spell, std::max(casterLevel, 1), game.arenaRandom, targetLevelByte);
		ignorePlayerHarm(game, &roll);
		applyRollToPlayer(game, roll, true, static_cast<int>(spell->cost), std::max(casterLevel, 1));

		if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Resisted)
		{
			GameWorldUI::setActionText("You resisted the spell.");
		}
		else if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Absorbed)
		{
			GameWorldUI::setActionText("You absorbed the spell.");
		}
		else if (roll.defense == PlayerEffectsState::IncomingSpellDefense::Reflected)
		{
			GameWorldUI::setActionText("You reflected the spell!");
			if (casterEntityInstID >= 0)
			{
				const SpellRoll reflectedRoll = rollSpell(*spell, std::max(casterLevel, 1), game.arenaRandom);
				applyRollToEntity(game, casterEntityInstID, spellIndex, reflectedRoll);
			}
		}
	}

	int pickEnemyAttackSpell(int preferredElement, ArenaRandom &random)
	{
		const ArenaTypes::Spellsg &spells = BinaryAssetLibrary::getInstance().getStandardSpells();
		int preferred[47];
		int preferredCount = 0;
		int any[47];
		int anyCount = 0;

		for (int i = 0; i < 47; i++)
		{
			const ArenaTypes::SpellData &spell = spells[i];
			if (getSpellName(spell).empty() || !hasActiveEffect(spell))
			{
				continue;
			}

			const int8_t targetType = static_cast<int8_t>(spell.targetType);
			if ((targetType != 2) && (targetType != 4))
			{
				continue;
			}

			// Pick hostile damage/status spells (exclude pure utility/cure/light).
			const uint8_t kind = spell.effects[0];
			if ((kind != 0) && (kind != 1) && (kind != 2) && (kind != 4) && (kind != 10) && (kind != 21))
			{
				continue;
			}

			any[anyCount++] = i;
			if ((preferredElement >= 0) && (static_cast<int>(spell.element) == preferredElement))
			{
				preferred[preferredCount++] = i;
			}
		}

		if (preferredCount > 0)
		{
			return preferred[random.next() % preferredCount];
		}

		if (anyCount > 0)
		{
			return any[random.next() % anyCount];
		}

		return -1;
	}

	void selectNextSpell(Game &game)
	{
		Player &player = game.player;
		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		if (!charClassDef.castsMagic || game.gameState.isCamping())
		{
			return;
		}

		if (player.selectedSpellIndex < 0)
		{
			GameWorldUI::setActionText("You do not know any spells.");
			return;
		}

		const int nextSpellIndex = findNextKnownSpell(player, player.selectedSpellIndex);
		if (nextSpellIndex < 0)
		{
			return;
		}

		player.selectedSpellIndex = nextSpellIndex;
		const ArenaTypes::SpellData *spell = tryGetSpell(player, nextSpellIndex);
		if (spell == nullptr)
		{
			return;
		}

		const std::string label = "Next spell: " + player.getSpellDisplayName(nextSpellIndex) + " (" + std::to_string(getSpellPointCost(*spell, player.level)) + " spell points)";
		GameWorldUI::setActionText(label.c_str());
	}

	void releasePendingAimClick()
	{
		gPendingAimIgnorePress = false;
	}

	void clearPendingAim()
	{
		gPendingAimSpellIndex = -1;
		gPendingAimCost = 0;
		gPendingAimCasterLevel = 0;
		gPendingAimIgnorePress = false;
	}

	bool handlePendingAimedSpellClick(Game &game, const Int2 &viewPoint, bool leftButton, bool pressed)
	{
		if (gPendingAimSpellIndex < 0)
		{
			return false;
		}

		if (!pressed)
		{
			gPendingAimIgnorePress = false;
			return false;
		}

		if (gPendingAimIgnorePress)
		{
			return true;
		}

		if (!leftButton)
		{
			refundPendingAimedSpell(game);
			GameWorldUI::setActionText("Spell cancelled.");
			return true;
		}

		const int spellIndex = gPendingAimSpellIndex;
		const int cost = gPendingAimCost;
		Player &player = game.player;
		const int casterLevel = (gPendingAimCasterLevel > 0) ? gPendingAimCasterLevel : player.level;
		gPendingAimSpellIndex = -1;
		gPendingAimCost = 0;
		gPendingAimCasterLevel = 0;
		const ArenaTypes::SpellData *spell = tryGetSpell(player, spellIndex);
		if (spell != nullptr)
		{
			GameWorldUI::startCastHands(spell->element);
		}

		if (!launchAimedSpell(game, spellIndex, viewPoint, casterLevel))
		{
			player.currentSpellPoints = std::min(player.currentSpellPoints + static_cast<double>(cost), player.maxSpellPoints);
			GameWorldUI::stopCastHands();
			GameWorldUI::setActionText("The spell could not be cast.");
			return true;
		}

		const std::string spellName = (spell != nullptr) ? getSpellName(*spell) : std::string();
		const std::string text = "Cast " + spellName + ".";
		GameWorldUI::setActionText(text.c_str());
		return true;
	}

	void castSelectedSpell(Game &game)
	{
		Player &player = game.player;
		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		if (!charClassDef.castsMagic || game.gameState.isCamping())
		{
			return;
		}

		if (player.effectsState.isSilenced())
		{
			GameWorldUI::setActionText("Silence spell prevents spell casting.");
			return;
		}

		const ArenaTypes::SpellData *spell = tryGetSpell(player, player.selectedSpellIndex);
		if ((spell == nullptr) || !playerKnowsSpell(player, player.selectedSpellIndex))
		{
			GameWorldUI::setActionText("You do not know any spells.");
			return;
		}

		const int cost = getSpellPointCost(*spell, player.level);
		if (static_cast<int>(player.currentSpellPoints) < cost)
		{
			GameWorldUI::setActionText("Not enough spell points.");
			return;
		}

		const std::string name = getSpellName(*spell);
		const SpellDelivery delivery = getDelivery(*spell);
		if (delivery == SpellDelivery::Touch)
		{
			const double ceilingScale = game.gameState.getActiveCeilingScale();
			const WorldDouble3 searchPoint = player.getEyePosition() + (player.forward * 1.25);
			CombatHitSearchResult hitSearchResult;
			CombatLogic::getHitSearchResult(searchPoint, 0.75, ceilingScale, game.sceneManager.voxelChunkManager, game.sceneManager.entityChunkManager, &hitSearchResult);
			if (hitSearchResult.entityCount <= 0)
			{
				GameWorldUI::setActionText("There is no target.");
				return;
			}
		}

		refundPendingAimedSpell(game);
		player.currentSpellPoints -= cost;
		player.effectsState.clearArmedDoorSpells();

		if (delivery == SpellDelivery::Aim)
		{
			gPendingAimSpellIndex = player.selectedSpellIndex;
			gPendingAimCost = cost;
			gPendingAimCasterLevel = 0;
			gPendingAimIgnorePress = true;
			GameWorldUI::setActionText("Select target...");
			return;
		}

		GameWorldUI::startCastHands(spell->element);

		if (delivery == SpellDelivery::Self)
		{
			SpellRoll roll = rollSpell(*spell, player.level, game.arenaRandom);
			ignorePlayerHarm(game, &roll);
			applyRollToPlayer(game, roll, false);
			const std::string text = makeCastMessage(name, roll, true);
			GameWorldUI::setActionText(text.c_str());
			return;
		}

		const double ceilingScale = game.gameState.getActiveCeilingScale();
		WorldDouble3 searchPoint = player.getEyePosition();
		double searchRadius = 3.0;
		if (delivery == SpellDelivery::Touch)
		{
			searchPoint = player.getEyePosition() + (player.forward * 1.25);
			searchRadius = 0.75;
		}
		else if (delivery == SpellDelivery::Area)
		{
			game.audioManager.playSoundOneShot(ArenaSoundName::Explode);
		}

		if (game.gameState.getActiveMapType() == MapType::City)
		{
			game.gameState.queueCityGuardEncounter(game, true);
		}

		CombatHitSearchResult hitSearchResult;
		CombatLogic::getHitSearchResult(searchPoint, searchRadius, ceilingScale, game.sceneManager.voxelChunkManager, game.sceneManager.entityChunkManager, &hitSearchResult);

		bool unimplemented = false;
		bool applied = false;
		int leechedKind = -1;
		int leechedTotal = 0;
		for (int i = 0; i < hitSearchResult.entityCount; i++)
		{
			const EntityInstanceID targetID = hitSearchResult.entities[i];
			const SpellRoll roll = rollSpell(*spell, player.level, game.arenaRandom, getEntityTargetLevelByte(game, targetID));
			unimplemented = unimplemented || roll.unimplemented;
			applied = applied || roll.applied || roll.kill;
			applyRollToEntity(game, targetID, player.selectedSpellIndex, roll);
			applyTransferToPlayer(game, targetID, roll);
			if (roll.leechAttribute >= 0)
			{
				if ((roll.leechAttribute != 12) || isEntitySpellcaster(game, targetID))
				{
					leechedKind = roll.leechAttribute;
					leechedTotal += roll.leechAmount;
				}
			}
		}

		SpellRoll summary;
		summary.applied = applied;
		summary.unimplemented = unimplemented;
		if (leechedKind >= 0)
		{
			summary.leechAttribute = leechedKind;
			summary.leechAmount = leechedTotal;
		}
		const std::string text = makeCastMessage(name, summary, true);
		GameWorldUI::setActionText(text.c_str());
	}

	int rollHostileDamage(int spellIndex, int playerLevel, ArenaRandom &random)
	{
		const ArenaTypes::SpellData *spell = tryGetStandardSpell(spellIndex);
		if (spell == nullptr)
		{
			return 0;
		}

		const ExeDataSpells &tables = BinaryAssetLibrary::getInstance().getExeData().spells;
		if (!tables.handlersValid)
		{
			return 10 + (random.next() % 40);
		}

		const SpellRoll roll = rollSpell(*spell, playerLevel, random);
		if (roll.kill)
		{
			return 100000;
		}

		if (roll.healthDelta < 0)
		{
			return -roll.healthDelta;
		}

		return 0;
	}

	int visualIndex(int element, ArenaRandom &random)
	{
		// 29CF:08DA. DGROUP 7F21 is four bytes per element. The projectile
		// flat is byte 1 or 3, chosen by a random bit. Element 5 is flat 5.
		// Those bytes are the fx_*.cfa / exp_*.cfa slots: 4 is fire (fx_fb).
		static const uint8_t elementFlats[5][4] =
		{
			{ 0x05, 0x04, 0x05, 0x04 },
			{ 0x08, 0x09, 0x08, 0x09 },
			{ 0x06, 0x07, 0x00, 0x01 },
			{ 0x02, 0x03, 0x02, 0x03 },
			{ 0x0A, 0x0B, 0x0A, 0x0B }
		};

		if (element == 5)
		{
			return 5;
		}

		if ((element < 0) || (element > 4))
		{
			element = 0;
		}

		const int variant = static_cast<int>(random.next() & 1);
		return elementFlats[element][(variant * 2) + 1];
	}

	bool isAreaAtRangeSpell(const Player &player, int spellIndex)
	{
		const ArenaTypes::SpellData *spell = tryGetSpell(player, spellIndex);
		return (spell != nullptr) && (static_cast<int8_t>(spell->targetType) == 4);
	}

	void castItemSpell(Game &game, int spellIndex, int level)
	{
		const ArenaTypes::SpellData *spell = tryGetStandardSpell(spellIndex);
		if (spell == nullptr)
		{
			return;
		}

		// 29CF:08BE. Gear passes 15. A guild trinket passes its type's cast level.
		const int itemLevel = std::max(level, 1);
		const SpellDelivery delivery = getDelivery(*spell);
		const std::string name = getSpellName(*spell);
		Player &player = game.player;
		if (delivery == SpellDelivery::Aim)
		{
			refundPendingAimedSpell(game);
			gPendingAimSpellIndex = spellIndex;
			gPendingAimCost = 0;
			gPendingAimCasterLevel = itemLevel;
			gPendingAimIgnorePress = true;
			GameWorldUI::setActionText("Select target...");
			return;
		}

		GameWorldUI::startCastHands(spell->element);
		if (delivery == SpellDelivery::Self)
		{
			SpellRoll roll = rollSpell(*spell, itemLevel, game.arenaRandom);
			ignorePlayerHarm(game, &roll);
			applyRollToPlayer(game, roll, false);
			const std::string text = makeCastMessage(name, roll, true);
			GameWorldUI::setActionText(text.c_str());
			return;
		}

		const double ceilingScale = game.gameState.getActiveCeilingScale();
		WorldDouble3 searchPoint = player.getEyePosition();
		double searchRadius = 3.0;
		if (delivery == SpellDelivery::Touch)
		{
			searchPoint = player.getEyePosition() + (player.forward * 1.25);
			searchRadius = 0.75;
		}
		else if (delivery == SpellDelivery::Area)
		{
			game.audioManager.playSoundOneShot(ArenaSoundName::Explode);
		}

		if (game.gameState.getActiveMapType() == MapType::City)
		{
			game.gameState.queueCityGuardEncounter(game, true);
		}

		CombatHitSearchResult hitSearchResult;
		CombatLogic::getHitSearchResult(searchPoint, searchRadius, ceilingScale, game.sceneManager.voxelChunkManager, game.sceneManager.entityChunkManager, &hitSearchResult);
		bool unimplemented = false;
		bool applied = false;
		int leechedKind = -1;
		int leechedTotal = 0;
		for (int i = 0; i < hitSearchResult.entityCount; i++)
		{
			const EntityInstanceID targetID = hitSearchResult.entities[i];
			const SpellRoll roll = rollSpell(*spell, itemLevel, game.arenaRandom, getEntityTargetLevelByte(game, targetID));
			unimplemented = unimplemented || roll.unimplemented;
			applied = applied || roll.applied || roll.kill;
			applyRollToEntity(game, targetID, spellIndex, roll);
			applyTransferToPlayer(game, targetID, roll);
			if (roll.leechAttribute >= 0)
			{
				if ((roll.leechAttribute != 12) || isEntitySpellcaster(game, targetID))
				{
					leechedKind = roll.leechAttribute;
					leechedTotal += roll.leechAmount;
				}
			}
		}

		SpellRoll summary;
		summary.applied = applied;
		summary.unimplemented = unimplemented;
		if (leechedKind >= 0)
		{
			summary.leechAttribute = leechedKind;
			summary.leechAmount = leechedTotal;
		}
		const std::string text = makeCastMessage(name, summary, true);
		GameWorldUI::setActionText(text.c_str());
	}

	void useInventorySlot(Game &game, int inventorySlot)
	{
		Player &player = game.player;
		ItemInventory &inventory = player.inventory;
		if ((inventorySlot < 0) || (inventorySlot >= inventory.getTotalSlotCount()))
		{
			return;
		}

		ItemInstance &item = inventory.getSlot(inventorySlot);
		if (!item.isValid())
		{
			return;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(item.defID);
		if (itemDef.isArtifact)
		{
			GameWorldUI::useArtifact(game);
			return;
		}

		if (itemDef.type == ItemType::Consumable)
		{
			if (itemDef.consumable.spellID == 0xFF)
			{
				// 29CF:0790 (use_item.rs): Restore Power adds 25 to SPELL_POINTS (capped at MAX_SPELL_POINTS).
				player.currentSpellPoints = std::min(player.currentSpellPoints + 25.0, player.maxSpellPoints);
				GameWorldUI::setActionText("You feel your spell points restored.");
			}
			else
			{
				const ArenaTypes::SpellData *spell = tryGetStandardSpell(itemDef.consumable.spellID);
				if (spell != nullptr)
				{
					// 29CF:0790: Potions cast at fixed level 16 (caster level byte 0x0F); bypass own spell defenses.
					SpellRoll roll = rollSpell(*spell, 16, game.arenaRandom);
					applyRollToPlayer(game, roll, false);
				}
			}

			item.stackAmount--;
			if (item.stackAmount <= 0)
			{
				item.clear();
			}

			return;
		}

		if (itemDef.type == ItemType::Trinket)
		{
			const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
			if (item.charges < 0)
			{
				if ((itemDef.trinket.typeID >= 0) && (itemDef.trinket.typeID < static_cast<int>(std::size(exeData.equipment.spellcastingItemChargeRanges))))
				{
					item.charges = std::max(static_cast<int>(exeData.equipment.spellcastingItemChargeRanges[itemDef.trinket.typeID].first), 1);
				}
				else
				{
					item.charges = 1;
				}
			}

			if (item.charges == 0)
			{
				GameWorldUI::setActionText("The item has no charges left.");
				return;
			}

			if (tryGetStandardSpell(itemDef.trinket.spellID) == nullptr)
			{
				return;
			}

			int castLevel = player.level;
			if ((itemDef.trinket.typeID >= 0) && (itemDef.trinket.typeID < static_cast<int>(std::size(exeData.equipment.spellcastingItemCastLevels))))
			{
				castLevel = exeData.equipment.spellcastingItemCastLevels[itemDef.trinket.typeID];
			}

			item.charges--;
			if (item.charges == 0)
			{
				player.setGearEnchantmentEquipped(item, itemDef, false);
				item.isEquipped = false;
			}

			SpellCast::castItemSpell(game, itemDef.trinket.spellID, castLevel);
			return;
		}

		int gearSpell = -1;
		if (itemDef.type == ItemType::Weapon)
		{
			gearSpell = itemDef.weapon.enchantSpell;
		}
		else if (itemDef.type == ItemType::Armor)
		{
			gearSpell = itemDef.armor.enchantSpell;
		}
		else if (itemDef.type == ItemType::Shield)
		{
			gearSpell = itemDef.shield.enchantSpell;
		}

		if ((gearSpell < 0) || !item.isEquipped)
		{
			return;
		}

		const ArenaTypes::SpellData *spell = tryGetStandardSpell(gearSpell);
		if (spell == nullptr)
		{
			return;
		}

		// 29CF:081F. The spell's cost is taken from the item's condition, divided by 15.
		// Breaks to condition 0 (repairable) rather than permanently deleting the item.
		const int wear = spell->cost / 15;
		if (static_cast<int>(item.condition) <= wear)
		{
			item.condition = 0;
			player.setGearEnchantmentEquipped(item, itemDef, false);
			item.isEquipped = false;
			if (itemDef.type == ItemType::Weapon)
			{
				player.setWeaponAnimationFromItem(player.getEquippedWeaponItemDefID());
			}
			const std::string brokenText = "Your " + itemDef.getDisplayNameWithoutQty() + " is broken.";
			GameWorldUI::setActionText(brokenText.c_str());
			return;
		}

		item.condition = static_cast<uint16_t>(item.condition - wear);
		SpellCast::castItemSpell(game, gearSpell, 15);
	}
}

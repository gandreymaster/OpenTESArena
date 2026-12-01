#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "CharacterEquipmentUiState.h"
#include "GameWorldUiState.h"
#include "Spellmaker.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/ArenaTypes.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/ExeData.h"
#include "../Assets/ExeUnpacker.h"
#include "../Assets/IMGFile.h"
#include "../Assets/TextureAsset.h"
#include "../Game/Game.h"
#include "../Input/InputActionName.h"
#include "../Player/Player.h"
#include "../Rendering/ArenaRenderUtils.h"
#include "../UI/ArenaFontName.h"
#include "../UI/UiContext.h"
#include "../UI/UiManager.h"
#include "../UI/FontLibrary.h"
#include "../UI/TextAlignment.h"
#include "../UI/TextEntry.h"
#include "../UI/TextRenderUtils.h"
#include "../Utilities/Color.h"

#include "components/debug/Debug.h"
#include "components/utilities/Buffer.h"
#include "components/vfs/manager.hpp"

namespace
{
	constexpr int DsBase = 0x3BA0 * 16;
	constexpr int DataBase = 0x3276 * 16;
	constexpr char SpellmakerContextName[] = "GameWorldSpellmaker";
	constexpr char LootContextName[] = "GameWorldLootPopUp";
	constexpr const char *FontName = ArenaFontName::Teeny;

	struct Control
	{
		int x, y, textX, textY;
		int16_t lo, hi, link, step;
		uint16_t field;
	};

	struct Session
	{
		std::vector<uint8_t> image;
		bool ready = false;
		uint8_t spell[0x55] = {};
		uint16_t costs[3] = {};
		uint16_t lowest[3] = {};
		uint16_t factors[3] = {};
		uint16_t costFunction = 0;
		int slot = 0;
		bool formOpen = false;
		bool listOpen = false;
		bool typing = false;
		bool viewing = false;
		bool pageClosed = false;
		bool ownedSpellContext = false;
		bool ownedLootContext = false;
		std::vector<int> pageOrder;
		int pageMark = 0;
		int formX = 0;
		int formY = 0;
		int formW = 0;
		int formH = 0;
		int costX = 0;
		int costY = 0;
		int doneX0 = 0;
		int doneY0 = 0;
		int doneX1 = 0;
		int doneY1 = 0;
		std::string formImage;
		std::string formTitle;
		std::string shownCost;
		std::vector<Control> controls;
		Color ink = Color(48, 24, 8);
		std::vector<std::vector<std::string>> descriptions;
		int elementSerial = 0;
	};

	Session session;

	uint8_t imageByte(int linear)
	{
		if ((linear < 0) || (linear >= static_cast<int>(session.image.size())))
		{
			return 0;
		}

		return session.image[static_cast<size_t>(linear)];
	}

	uint8_t d8(int offset)
	{
		return imageByte(DsBase + offset);
	}

	uint16_t d16(int offset)
	{
		return static_cast<uint16_t>(d8(offset) | (d8(offset + 1) << 8));
	}

	uint8_t data8(int offset)
	{
		return imageByte(DataBase + offset);
	}

	uint16_t data16(int offset)
	{
		return static_cast<uint16_t>(data8(offset) | (data8(offset + 1) << 8));
	}

	std::string readCString(int linear, int maxLength)
	{
		std::string text;
		for (int i = 0; i < maxLength; i++)
		{
			const char c = static_cast<char>(imageByte(linear + i));
			if (c == '\0')
			{
				break;
			}

			text.push_back(c);
		}

		return text;
	}

	std::string dstr(int offset)
	{
		return readCString(DsBase + offset, 80);
	}

	int skipStrings(int offset, int count)
	{
		int at = offset;
		for (int i = 0; i < count; i++)
		{
			int walked = 0;
			while ((walked < 3000) && (d8(at) != 0))
			{
				at++;
				walked++;
			}

			at++;
		}

		return at;
	}

	std::string nthString(int offset, int index)
	{
		return dstr(skipStrings(offset, index));
	}

	uint16_t spellWord(int offset)
	{
		if ((offset < 0) || (offset + 1 >= 0x55))
		{
			return 0;
		}

		return static_cast<uint16_t>(session.spell[offset] | (session.spell[offset + 1] << 8));
	}

	void setSpellWord(int offset, uint16_t value)
	{
		if ((offset < 0) || (offset + 1 >= 0x55))
		{
			return;
		}

		session.spell[offset] = static_cast<uint8_t>(value);
		session.spell[offset + 1] = static_cast<uint8_t>(value >> 8);
	}

	int fieldAddress(uint16_t field)
	{
		return (session.slot * 2) + field;
	}

	uint16_t fieldWord(uint16_t field)
	{
		return spellWord(fieldAddress(field));
	}

	void setFieldWord(uint16_t field, uint16_t value)
	{
		setSpellWord(fieldAddress(field), value);
	}

	void allowAll(uint8_t allowed[25])
	{
		for (int i = 0; i < 25; i++)
		{
			allowed[i] = 1;
		}

		allowed[7] = 0;
		allowed[8] = 0;
		allowed[0x0E] = 0;
	}

	void recomputeAllowed(uint8_t allowed[25])
	{
		allowAll(allowed);
		for (int i = 0; i < 3; i++)
		{
			const uint8_t effect = session.spell[0x29 + i];
			if (effect == 0xFF)
			{
				continue;
			}

			for (int kind = 0; kind < 25; kind++)
			{
				allowed[kind] = static_cast<uint8_t>(allowed[kind] & data8(0x6430 + (effect * 0x19) + kind));
			}
		}
	}

	void clearSpell()
	{
		std::fill(std::begin(session.spell), std::end(session.spell), static_cast<uint8_t>(0));
		session.spell[0x29] = 0xFF;
		session.spell[0x2A] = 0xFF;
		session.spell[0x2B] = 0xFF;
		session.costs[0] = 0;
		session.costs[1] = 0;
		session.costs[2] = 0;
		session.lowest[0] = 0;
		session.lowest[1] = 0;
		session.lowest[2] = 0;
		session.formOpen = false;
		session.typing = false;
	}

	void emptySlot(int slot)
	{
		session.spell[0x29 + slot] = 0xFF;
		session.spell[0x2C + slot] = 0xFF;
		session.spell[0x2F + slot] = 0xFF;
	}

	void zeroSlotWords(int slot)
	{
		for (int row = 0; row < 6; row++)
		{
			setSpellWord((row * 6) + (slot * 2), 0);
		}
	}

	std::string effectName(int slot)
	{
		const uint8_t effect = session.spell[0x29 + slot];
		std::string name = nthString(0x52C1, effect);
		const uint16_t list = d16(0x5426 + (effect * 2));
		if (list == 0)
		{
			return name;
		}

		const uint8_t kind = session.spell[0x2C + slot];
		name.push_back(' ');
		name += nthString(list, kind);
		const uint8_t sub = session.spell[0x2F + slot] & 0x0F;
		int subList = 0;
		if (list == 0x563A)
		{
			if (kind != 2)
			{
				return name;
			}

			subList = 0x55CD;
		}
		else if (list == 0x5652)
		{
			subList = (kind == 0) ? 0x55CD : 0x5561;
		}
		else
		{
			return name;
		}

		name.push_back(' ');
		name += nthString(subList, sub);
		return name;
	}

	std::string codeName(int slot)
	{
		const uint8_t effect = session.spell[0x29 + slot];
		const uint16_t list = d16(0x5426 + (effect * 2));
		const uint8_t kind = session.spell[0x2C + slot];
		const uint8_t packed = session.spell[0x2F + slot];
		int source = list;
		int index = kind;
		if (((list == 0x563A) && (kind == 2)) || (list == 0x5652))
		{
			switch ((packed >> 4) & 0x0F)
			{
			case 2:
				source = 0x563A;
				break;
			case 3:
				source = 0x5561;
				break;
			default:
				source = 0x55CD;
				break;
			}

			index = packed & 0x0F;
		}

		if (source == 0)
		{
			return std::string();
		}

		return nthString(source, index);
	}

	std::string applyCodes(const std::string &line, int slot)
	{
		const uint16_t flags = spellWord(0x27);
		std::string out;
		for (size_t i = 0; i < line.size(); i++)
		{
			if ((line[i] != '%') || (i + 1 >= line.size()))
			{
				out.push_back(line[i]);
				continue;
			}

			const char code = line[++i];
			if ((code >= '0') && (code <= '5'))
			{
				out += std::to_string(spellWord(((code - '0') * 6) + (slot * 2)));
			}
			else if (code == '%')
			{
				out.push_back('%');
			}
			else if (code == 'a')
			{
				out += std::to_string(d16(0x5873));
			}
			else if (code == 'b')
			{
				if ((flags & 0x100) != 0)
				{
					out += dstr(0x58A5);
				}
			}
			else if (code == 'c')
			{
				out += codeName(slot);
			}
			else if (code == 'e')
			{
				out += dstr(((flags & 0x40) != 0) ? 0x589F : 0x5898);
			}
			else
			{
				out += dstr(((flags & 0x80) != 0) ? 0x5888 : 0x5875);
			}
		}

		return out;
	}

	void loadDescriptions()
	{
		if (!session.descriptions.empty())
		{
			return;
		}

		Buffer<std::byte> src;
		if (!VFS::Manager::get().read("SPELLMKR.TXT", &src))
		{
			return;
		}

		session.descriptions.resize(43);
		const std::string text(reinterpret_cast<const char*>(src.begin()), static_cast<size_t>(src.getCount()));
		int index = -1;
		size_t at = 0;
		while (at < text.size())
		{
			size_t end = text.find('\n', at);
			if (end == std::string::npos)
			{
				end = text.size();
			}

			std::string line = text.substr(at, end - at);
			if (!line.empty() && (line.back() == '\r'))
			{
				line.pop_back();
			}

			at = end + 1;
			if (!line.empty() && (line.front() == '#'))
			{
				index = (line.size() >= 3) ? std::stoi(line.substr(1, 2)) : -1;
				continue;
			}

			if ((index >= 0) && (index < static_cast<int>(session.descriptions.size())))
			{
				session.descriptions[index].emplace_back(std::move(line));
			}
		}
	}

	int descriptionIndex(int slot)
	{
		const uint8_t effect = session.spell[0x29 + slot];
		int value = d16(0x5471 + (effect * 2));
		if (value >= 0x32)
		{
			value = d8(value + session.spell[0x2C + slot]);
		}

		return value;
	}

	bool div32(uint16_t dx, uint16_t ax, uint16_t by, uint16_t *quotient)
	{
		if (by == 0)
		{
			return false;
		}

		const uint32_t value = (static_cast<uint32_t>(dx) << 16) | ax;
		const uint32_t result = value / by;
		if (result > 0xFFFF)
		{
			return false;
		}

		*quotient = static_cast<uint16_t>(result);
		return true;
	}

	void mul16(uint16_t a, uint16_t b, uint16_t *hi, uint16_t *lo)
	{
		const uint32_t product = static_cast<uint32_t>(a) * b;
		*hi = static_cast<uint16_t>(product >> 16);
		*lo = static_cast<uint16_t>(product);
	}

	uint16_t slotWord(int offset)
	{
		return spellWord((session.slot * 2) + offset);
	}

	bool product70dc(uint16_t *hiOut, uint16_t *loOut)
	{
		uint16_t hi = 0;
		uint16_t base = 0;
		mul16(slotWord(0), session.factors[0], &hi, &base);
		uint16_t quotient = 0;
		if (!div32(0, slotWord(6), slotWord(0x18), &quotient))
		{
			return false;
		}

		uint16_t scaled = 0;
		mul16(quotient, session.factors[1], &hi, &scaled);
		const uint16_t sum = static_cast<uint16_t>(scaled + base);
		session.costs[session.slot] = sum;
		*hiOut = hi;
		*loOut = sum;
		return true;
	}

	bool product70f6(uint16_t *out)
	{
		const uint16_t averageLow = static_cast<uint16_t>(slotWord(0) + slotWord(6)) >> 1;
		const uint16_t averageHigh = static_cast<uint16_t>(slotWord(0x0C) + slotWord(0x12)) >> 1;
		uint16_t quotient = 0;
		if (!div32(0, averageHigh, slotWord(0x18), &quotient))
		{
			return false;
		}

		uint16_t hi = 0;
		uint16_t scaled = 0;
		uint16_t base = 0;
		mul16(quotient, session.factors[1], &hi, &scaled);
		mul16(session.factors[0], averageLow, &hi, &base);
		*out = static_cast<uint16_t>(base + scaled);
		return true;
	}

	bool runCostFunction()
	{
		const int slot = session.slot;
		auto fail = [slot]()
		{
			session.costs[slot] = 0;
			return false;
		};

		const uint16_t flags = slotWord(0x27);
		uint16_t hi = 0;
		uint16_t lo = 0;
		switch (session.costFunction)
		{
		case 0x6F9C:
			if (!product70f6(&lo))
			{
				return fail();
			}

			session.costs[slot] = lo;
			break;
		case 0x6FA3:
			if (!product70f6(&lo))
			{
				return fail();
			}

			session.costs[slot] = lo;
			mul16(slotWord(0x1E), session.factors[2], &hi, &lo);
			session.costs[slot] = static_cast<uint16_t>(session.costs[slot] + lo);
			break;
		case 0x6FB4:
		case 0x704D:
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			session.costs[slot] = lo;
			break;
		case 0x6FBE:
		{
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			uint16_t quotient = 0;
			if (!div32(0, slotWord(0x1E), 6, &quotient))
			{
				return fail();
			}

			mul16(quotient, session.factors[2], &hi, &lo);
			lo = static_cast<uint16_t>(lo + session.costs[slot]);
			uint16_t productHi = 0;
			mul16(lo, slotWord(0x0C), &productHi, &lo);
			if (!div32(productHi, lo, slotWord(0x12), &quotient))
			{
				return fail();
			}

			session.costs[slot] = quotient;
			break;
		}
		case 0x6FDF:
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			mul16(lo, slotWord(0x1E), &hi, &lo);
			if (!div32(hi, lo, slotWord(0x0C), &lo))
			{
				return fail();
			}

			session.costs[slot] = lo;
			break;
		case 0x6FEF:
		{
			mul16(slotWord(0), session.factors[0], &hi, &lo);
			session.costs[slot] = lo;
			const uint16_t value = slotWord(0x1E);
			const uint16_t quotient = static_cast<uint16_t>(value / 5);
			const uint16_t packed = static_cast<uint16_t>(((value % 5) << 8) | quotient);
			mul16(packed, session.factors[1], &hi, &lo);
			lo = static_cast<uint16_t>(lo + session.costs[slot]);
			uint16_t productHi = 0;
			mul16(lo, slotWord(0x18), &productHi, &lo);
			if (!div32(productHi, lo, slotWord(6), &lo))
			{
				return fail();
			}

			session.costs[slot] = lo;
			break;
		}
		case 0x6FF9:
		case 0x7065:
			mul16(slotWord(0), session.factors[0], &hi, &lo);
			session.costs[slot] = lo;
			break;
		case 0x7006:
			mul16(slotWord(0), session.factors[0], &hi, &lo);
			session.costs[slot] = lo;
			mul16(slotWord(0x1E), session.factors[1], &hi, &lo);
			lo = static_cast<uint16_t>(lo + session.costs[slot]);
			if ((flags & 0x80) != 0)
			{
				lo = static_cast<uint16_t>(lo + lo);
			}

			session.costs[slot] = lo;
			break;
		case 0x7029:
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			session.costs[slot] = static_cast<uint16_t>(session.costs[slot] + lo);
			break;
		case 0x7033:
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			if ((flags & 0x100) == 0)
			{
				lo = static_cast<uint16_t>(lo << 2);
			}

			mul16(lo, slotWord(0x1E), &hi, &lo);
			if (!div32(hi, lo, slotWord(0x0C), &lo))
			{
				return fail();
			}

			session.costs[slot] = lo;
			break;
		case 0x7054:
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			mul16(slotWord(0x1E), session.factors[2], &hi, &lo);
			session.costs[slot] = static_cast<uint16_t>(session.costs[slot] + lo);
			break;
		case 0x7072:
		{
			if (!product70dc(&hi, &lo))
			{
				return fail();
			}

			uint16_t quotient = 0;
			if (!div32(0, slotWord(0x1E), slotWord(0x0C), &quotient))
			{
				return fail();
			}

			mul16(quotient, session.factors[2], &hi, &lo);
			session.costs[slot] = static_cast<uint16_t>(session.costs[slot] + lo);
			break;
		}
		case 0x7088:
		{
			mul16(slotWord(0), session.factors[0], &hi, &lo);
			session.costs[slot] = lo;
			uint16_t quotient = 0;
			if (!div32(0, static_cast<uint16_t>(0x3C - slotWord(6)), 5, &quotient))
			{
				return fail();
			}

			mul16(quotient, session.factors[1], &hi, &lo);
			session.costs[slot] = static_cast<uint16_t>(session.costs[slot] + lo);
			if (!div32(0, slotWord(0x18), 0x1E, &quotient))
			{
				return fail();
			}

			mul16(quotient, session.factors[2], &hi, &lo);
			session.costs[slot] = static_cast<uint16_t>(session.costs[slot] + lo);
			break;
		}
		default:
			return fail();
		}

		return true;
	}

	const uint8_t *classFactors()
	{
		const Player &player = GameWorldUI::state.game->player;
		if ((player.charClassDefID < 0) || (player.charClassDefID >= 18))
		{
			return nullptr;
		}

		const uint8_t classId = BinaryAssetLibrary::getInstance().getExeData().charClasses.classNumbersToIDs[player.charClassDefID];
		int offset = 0;
		if (classId == 0x24)
		{
			offset = 0x53DB;
		}
		else if (classId == 0xE5)
		{
			offset = 0x540D;
		}
		else if (classId == 0x22)
		{
			offset = 0x53F4;
		}
		else
		{
			return nullptr;
		}

		static uint8_t factors[25];
		for (int i = 0; i < 25; i++)
		{
			factors[i] = d8(offset + i);
		}

		return factors;
	}

	std::string shownEffectCost()
	{
		uint16_t value = static_cast<uint16_t>(session.costs[session.slot] + session.costs[session.slot]);
		const uint8_t *factors = classFactors();
		if (factors != nullptr)
		{
			const uint8_t effect = session.spell[0x29 + session.slot];
			const uint16_t factor = factors[effect];
			uint16_t hi = 0;
			uint16_t lo = 0;
			mul16(value, factor, &hi, &lo);
			value = static_cast<uint16_t>(((static_cast<uint32_t>(hi) << 16) | lo) >> 1);
		}

		return std::to_string(value);
	}

	void noElement()
	{
		for (int i = 0; i < 3; i++)
		{
			const uint8_t effect = session.spell[0x29 + i];
			if (effect == 0xFF)
			{
				continue;
			}

			if (d8(0x5458 + effect) != 0)
			{
				if (session.spell[0x26] == 5)
				{
					session.spell[0x26] = 4;
				}

				return;
			}
		}

		session.spell[0x26] = 5;
	}

	bool elementLocked()
	{
		for (int i = 0; i < 3; i++)
		{
			const uint8_t effect = session.spell[0x29 + i];
			if ((effect != 0xFF) && (d8(0x5458 + effect) != 0))
			{
				return false;
			}
		}

		return true;
	}

	std::pair<uint16_t, bool> lowestTarget()
	{
		uint16_t marker = 0;
		uint16_t highest = 0;
		for (int i = 0; i < 3; i++)
		{
			if (session.spell[0x29 + i] == 0xFF)
			{
				continue;
			}

			const uint16_t value = session.lowest[i];
			marker = (value == 0xFFFF) ? 0xFFFF : 0;
			if (highest < value)
			{
				highest = value;
			}
		}

		if (marker != 0)
		{
			return { 0, true };
		}

		return { highest, false };
	}

	uint16_t targetSteps(uint16_t target)
	{
		uint16_t sum = 0;
		for (int i = 0; i < 3; i++)
		{
			if (session.spell[0x29 + i] == 0xFF)
			{
				continue;
			}

			uint16_t value = session.lowest[i];
			if (value == 0xFFFF)
			{
				value = 0;
			}

			sum = static_cast<uint16_t>(sum + (target - value));
		}

		return sum;
	}

	uint16_t totalCost()
	{
		const uint8_t *factors = classFactors();
		if (factors == nullptr)
		{
			return static_cast<uint16_t>(session.costs[0] + session.costs[1] + session.costs[2]);
		}

		uint16_t sum = 0;
		for (int i = 0; i < 3; i++)
		{
			const uint8_t effect = session.spell[0x29 + i];
			if (effect == 0xFF)
			{
				continue;
			}

			uint16_t hi = 0;
			uint16_t lo = 0;
			mul16(session.costs[i], factors[effect], &hi, &lo);
			const uint16_t halved = static_cast<uint16_t>(((static_cast<uint32_t>(hi) << 16) | lo) >> 1);
			sum = static_cast<uint16_t>(sum + halved);
		}

		return sum;
	}

	std::pair<uint16_t, uint16_t> spellCost()
	{
		noElement();
		const uint16_t floor = lowestTarget().first;
		if (static_cast<uint8_t>(floor) > session.spell[0x24])
		{
			session.spell[0x24] = static_cast<uint8_t>(floor);
		}

		const uint16_t target = session.spell[0x24];
		const uint16_t steps = static_cast<uint16_t>(targetSteps(target) + 2);
		uint16_t hi = 0;
		uint16_t lo = 0;
		mul16(totalCost(), steps, &hi, &lo);
		const uint16_t cost = static_cast<uint16_t>(lo >> 1);
		const int level = std::max(GameWorldUI::state.game->player.level, 1);
		return { cost, static_cast<uint16_t>(cost / level) };
	}

	void loadFactorsAndForm()
	{
		const uint8_t effect = session.spell[0x29 + session.slot];
		const uint8_t kind = session.spell[0x2C + session.slot];
		uint16_t factorAt = d16(0x54D5 + (effect * 2));
		if (factorAt >= 0x5543)
		{
			factorAt = d16(factorAt + (kind * 2));
		}

		factorAt = static_cast<uint16_t>(factorAt + 0x58B7);
		for (int i = 0; i < 3; i++)
		{
			session.factors[i] = d16(factorAt + (i * 2));
		}

		uint16_t lowest = d16(0x54A3 + (effect * 2));
		if ((lowest > 5) && (lowest != 0xFFFF))
		{
			const uint8_t index = session.spell[0x2C + session.slot];
			const int8_t lookedUp = static_cast<int8_t>(d8(lowest + index));
			lowest = static_cast<uint16_t>(lookedUp);
		}

		session.lowest[session.slot] = lowest;

		uint8_t formByte = d8(0x5507 + effect);
		if ((formByte == 0) || (formByte == 0xFF) || (formByte == 0xFE))
		{
			int table = 0x55A3;
			if (formByte == 0)
			{
				table = 0x55BE;
			}
			else if (effect == 0)
			{
				table = 0x5543;
			}

			formByte = d8(table + kind);
		}

		const bool alternate = (formByte & 0x80) != 0;
		int formNumber = formByte & 0x7F;
		session.formImage = "FORM" + std::to_string(formNumber) + (alternate ? "A.IMG" : ".IMG");
		if (alternate)
		{
			if (formNumber == 4)
			{
				formNumber = 0x10;
			}
			else if (formNumber == 6)
			{
				formNumber = 0x11;
			}
		}

		const int record = d16(0x57A2 + ((formNumber - 1) * 2));
		session.costFunction = d16(0x57C4 + ((formNumber - 1) * 2));
		session.formTitle = effectName(session.slot);
		session.controls.clear();
		const int count = data16(record + 4);
		session.costX = data16(record + 6);
		session.costY = data16(record + 8);
		session.doneX0 = static_cast<int16_t>(data16(record + 0x0A));
		session.doneY0 = static_cast<int16_t>(data16(record + 0x0C));
		session.doneX1 = static_cast<int16_t>(data16(record + 0x0E));
		session.doneY1 = static_cast<int16_t>(data16(record + 0x10));
		for (int i = 0; i < count; i++)
		{
			const int at = record + 0x12 + (0x12 * i);
			Control control;
			control.x = data16(at);
			control.y = data16(at + 2);
			control.textX = data16(at + 4);
			control.textY = data16(at + 6);
			control.lo = static_cast<int16_t>(data16(at + 8));
			control.hi = static_cast<int16_t>(data16(at + 0x0A));
			control.field = data16(at + 0x0C);
			control.link = static_cast<int16_t>(data16(at + 0x0E));
			control.step = static_cast<int16_t>(data16(at + 0x10));
			if (control.lo >= 0)
			{
				const int16_t value = static_cast<int16_t>(fieldWord(control.field));
				if (value < control.lo)
				{
					setFieldWord(control.field, static_cast<uint16_t>(control.lo));
				}
				else if (value > control.hi)
				{
					setFieldWord(control.field, static_cast<uint16_t>(control.hi));
				}
			}

			session.controls.emplace_back(control);
		}

		runCostFunction();
		session.shownCost = shownEffectCost();
		session.formOpen = true;
	}

	int textWidth(const std::string &text)
	{
		const FontLibrary &fonts = FontLibrary::getInstance();
		int index = 0;
		if (!fonts.tryGetDefinitionIndex(FontName, &index))
		{
			return static_cast<int>(text.size()) * 4;
		}

		return TextRenderUtils::getLinePixelWidth(text, fonts.getDefinition(index));
	}

	void addText(UiManager &uiManager, Renderer &renderer, int x, int y, const std::string &text, TextAlignment alignment, bool cursor = false, int drawOrder = 2, const Color *color = nullptr)
	{
		if (text.empty())
		{
			return;
		}

		int drawX = x;
		if (alignment == TextAlignment::TopRight)
		{
			drawX -= textWidth(text);
		}
		else if (alignment == TextAlignment::MiddleCenter)
		{
			drawX -= textWidth(text) / 2;
		}

		UiElementInitInfo element;
		element.name = "SpellmakerText" + std::to_string(session.elementSerial++);
		element.position = Int2(drawX, y);
		element.pivotType = UiPivotType::TopLeft;
		element.drawOrder = drawOrder;

		UiTextBoxInitInfo info;
		info.text = text;
		info.fontName = FontName;
		info.alignment = TextAlignment::TopLeft;
		info.defaultColor = (color != nullptr) ? *color : session.ink;
		info.hasCursor = cursor;
		if (cursor)
		{
			info.worstCaseText = std::string(31, 'M');
		}
		uiManager.createTextBox(element, info, GameWorldUI::state.spellmakerContextInstID, renderer);
	}

	void addButton(UiManager &uiManager, int x, int y, int width, int height, MouseButtonTypeFlags buttons, const std::function<void()> &callback)
	{
		UiElementInitInfo element;
		element.name = "SpellmakerButton" + std::to_string(session.elementSerial++);
		element.position = Int2(x, y);
		element.pivotType = UiPivotType::TopLeft;
		element.sizeType = UiTransformSizeType::Manual;
		element.size = Int2(std::max(width, 1), std::max(height, 1));
		element.drawOrder = 3;

		UiButtonInitInfo info;
		info.mouseButtonFlags = buttons;
		info.callback = [callback](MouseButtonType)
		{
			callback();
		};
		uiManager.createButton(element, info, GameWorldUI::state.spellmakerContextInstID);
	}

	void closeList()
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.clearContextElements(GameWorldUI::state.lootPopUpContextInstID, game.inputManager, game.renderer);
		game.uiManager.setContextEnabled(GameWorldUI::state.lootPopUpContextInstID, false);
		session.listOpen = false;
	}

	void redraw();
	void showList(const std::string &title, const std::vector<std::string> &items, const std::function<void(int)> &onPick);
	void editCurrent();
	void pickEffect();
	void pickKind();
	void pickTransfer();
	void onEffects();
	void onTarget();
	void onElement();
	void onNew();
	void onBuy();
	void leave();
	void leavePage();
	void loadViewedSpell();
	void storeViewedName();

	void resume()
	{
		if (session.listOpen || session.pageClosed)
		{
			return;
		}

		Game &game = *GameWorldUI::state.game;
		game.uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, true);
		redraw();
	}

	void showList(const std::string &title, const std::vector<std::string> &items, const std::function<void(int)> &onPick)
	{
		session.listOpen = true;
		session.typing = false;
		Game &game = *GameWorldUI::state.game;
		game.inputManager.setTextInputMode(false);
		UiManager &uiManager = game.uiManager;
		uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, false);
		uiManager.clearContextElements(GameWorldUI::state.lootPopUpContextInstID, game.inputManager, game.renderer);

		constexpr int panelX = 48;
		constexpr int panelY = 20;
		constexpr int panelWidth = 224;
		constexpr int panelHeight = 150;
		UiElementInitInfo panel;
		panel.name = "SpellmakerListPanel";
		panel.position = Int2(panelX, panelY);
		panel.sizeType = UiTransformSizeType::Manual;
		panel.size = Int2(panelWidth, panelHeight);
		const UiTextureID panelTexture = uiManager.getOrAddTexture(UiTexturePatternType::Parchment, panelWidth, panelHeight, game.textureManager, game.renderer);
		uiManager.createImage(panel, panelTexture, GameWorldUI::state.lootPopUpContextInstID, game.renderer);

		UiElementInitInfo titleElement;
		titleElement.name = "SpellmakerListTitle";
		titleElement.position = Int2(panelX + (panelWidth / 2), panelY + 10);
		titleElement.pivotType = UiPivotType::Middle;
		titleElement.drawOrder = 2;
		UiTextBoxInitInfo titleInfo;
		titleInfo.text = title;
		titleInfo.fontName = FontName;
		titleInfo.alignment = TextAlignment::MiddleCenter;
		titleInfo.defaultColor = Color(90, 24, 8);
		uiManager.createTextBox(titleElement, titleInfo, GameWorldUI::state.lootPopUpContextInstID, game.renderer);

		const FontLibrary &fonts = FontLibrary::getInstance();
		int fontIndex = 0;
		if (!fonts.tryGetDefinitionIndex(FontName, &fontIndex))
		{
			closeList();
			resume();
			return;
		}

		std::string dummy;
		for (int i = 0; i < 8; i++)
		{
			if (i > 0)
			{
				dummy.push_back('\n');
			}

			dummy += std::string(28, TextRenderUtils::LARGEST_CHAR);
		}

		const TextRenderTextureGenInfo gen = TextRenderUtils::makeTextureGenInfo(dummy, fonts.getDefinition(fontIndex));
		UiListBoxInitInfo listInfo;
		listInfo.textureWidth = gen.width;
		listInfo.textureHeight = gen.height;
		listInfo.fontName = FontName;
		listInfo.defaultTextColor = Color(48, 16, 4);
		listInfo.highlightedTextColor = Color(120, 28, 8);
		listInfo.isHighlightEnabled = false;
		UiElementInitInfo listElement;
		listElement.name = "SpellmakerListBox";
		listElement.position = Int2(panelX + 12, panelY + 22);
		listElement.drawOrder = 1;
		const UiElementInstanceID listId = uiManager.createListBox(listElement, listInfo, GameWorldUI::state.lootPopUpContextInstID, game.renderer);
		for (int i = 0; i < static_cast<int>(items.size()); i++)
		{
			UiListBoxItem item;
			std::string label = items[i];
			if (label.size() > 28)
			{
				label.resize(28);
			}

			item.init(label, std::nullopt, [onPick, i](MouseButtonType)
			{
				closeList();
				onPick(i);
				if (!session.listOpen)
				{
					resume();
				}
			});
			uiManager.insertBackListBoxItem(listId, std::move(item));
		}

		auto scroll = [&uiManager, listId](const char *name, const char *label, Int2 position, bool up)
		{
			UiElementInitInfo textElement;
			textElement.name = name;
			textElement.position = position;
			textElement.drawOrder = 2;
			UiTextBoxInitInfo textInfo;
			textInfo.text = label;
			textInfo.fontName = FontName;
			textInfo.defaultColor = Color(90, 24, 8);
			const UiElementInstanceID textId = uiManager.createTextBox(textElement, textInfo, GameWorldUI::state.lootPopUpContextInstID, GameWorldUI::state.game->renderer);
			const Rect rect = uiManager.getTransformGlobalRect(textId);
			UiElementInitInfo buttonElement;
			buttonElement.name = std::string(name) + "Button";
			buttonElement.position = rect.getTopLeft();
			buttonElement.sizeType = UiTransformSizeType::Manual;
			buttonElement.size = Int2(std::max(rect.width, 24), std::max(rect.height, 10));
			UiButtonInitInfo buttonInfo;
			buttonInfo.callback = [up, listId](MouseButtonType)
			{
				UiManager &ui = GameWorldUI::state.game->uiManager;
				if (up)
				{
					ui.scrollListBoxUp(listId);
				}
				else
				{
					ui.scrollListBoxDown(listId);
				}
			};
			uiManager.createButton(buttonElement, buttonInfo, GameWorldUI::state.lootPopUpContextInstID);
		};
		scroll("SpellmakerListUp", "Up", Int2(panelX + 12, panelY + panelHeight - 14), true);
		scroll("SpellmakerListDown", "Down", Int2(panelX + panelWidth - 40, panelY + panelHeight - 14), false);

		UiElementInitInfo backElement;
		backElement.name = "SpellmakerListBack";
		backElement.sizeType = UiTransformSizeType::Manual;
		backElement.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
		UiButtonInitInfo backInfo;
		backInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
		backInfo.callback = [onPick](MouseButtonType)
		{
			closeList();
			onPick(-1);
			if (!session.listOpen)
			{
				resume();
			}
		};
		uiManager.createButton(backElement, backInfo, GameWorldUI::state.lootPopUpContextInstID);
		uiManager.addInputActionListener(InputActionName::Back, [onPick](const InputActionCallbackValues &values)
		{
			if (!values.performed)
			{
				return;
			}

			closeList();
			onPick(-1);
			if (!session.listOpen)
			{
				resume();
			}
		}, LootContextName, game.inputManager);
		uiManager.setContextEnabled(GameWorldUI::state.lootPopUpContextInstID, true);
	}

	void say(const std::string &text, const std::function<void()> &after)
	{
		session.typing = false;
		Game &game = *GameWorldUI::state.game;
		game.inputManager.setTextInputMode(false);
		game.uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, false);
		std::string cleaned = text;
		for (char &c : cleaned)
		{
			if (c == '\r')
			{
				c = '\n';
			}
		}

		GameWorldUI::showTextPopUp(cleaned.c_str(), ArenaFontName::A, TextAlignment::TopLeft, [after]()
		{
			Game &game = *GameWorldUI::state.game;
			game.uiManager.disableTopMostContext();
			game.uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, true);
			if (after)
			{
				after();
			}
		});
	}

	void pickEffect()
	{
		uint8_t allowed[25];
		recomputeAllowed(allowed);
		std::vector<int> ids;
		std::vector<std::string> names;
		for (int effect = 0; effect < 25; effect++)
		{
			if (allowed[effect] == 0)
			{
				continue;
			}

			ids.emplace_back(effect);
			names.emplace_back(nthString(0x52C1, effect));
		}

		showList("Which category ?", names, [ids](int pick)
		{
			if (pick < 0)
			{
				emptySlot(session.slot);
				return;
			}

			session.spell[0x29 + session.slot] = static_cast<uint8_t>(ids[pick]);
			if (d16(0x5426 + (ids[pick] * 2)) == 0)
			{
				loadFactorsAndForm();
				return;
			}

			pickKind();
		});
	}

	void pickKind()
	{
		const uint8_t effect = session.spell[0x29 + session.slot];
		const uint16_t list = d16(0x5426 + (effect * 2));
		const int count = d16(0x56F5 + (effect * 2));
		std::vector<std::string> names;
		for (int i = 0; i < count; i++)
		{
			names.emplace_back(nthString(list, i));
		}

		showList(nthString(0x52C1, effect), names, [list](int pick)
		{
			if (pick < 0)
			{
				emptySlot(session.slot);
				return;
			}

			session.spell[0x2C + session.slot] = static_cast<uint8_t>(pick);
			if ((list == 0x5652) || ((list == 0x563A) && (pick == 2)))
			{
				pickTransfer();
				return;
			}

			loadFactorsAndForm();
		});
	}

	void pickTransfer()
	{
		const uint8_t effect = session.spell[0x29 + session.slot];
		const uint16_t list = d16(0x5426 + (effect * 2));
		const bool attribute = (list == 0x563A) || (session.spell[0x2C + session.slot] == 0);
		const int subList = attribute ? 0x55CD : 0x5561;
		const int count = attribute ? 8 : 3;
		std::vector<std::string> names;
		for (int i = 0; i < count; i++)
		{
			names.emplace_back(nthString(subList, i));
		}

		showList(nthString(0x52C1, effect), names, [count](int pick)
		{
			if (pick < 0)
			{
				emptySlot(session.slot);
				return;
			}

			const uint8_t value = static_cast<uint8_t>(static_cast<uint8_t>(pick) | (static_cast<uint8_t>(count) << 4));
			session.spell[0x2F + session.slot] = value;
			loadFactorsAndForm();
		});
	}

	void chooseSlot(const std::function<void(int)> &thenFn)
	{
		std::vector<int> slots;
		std::vector<std::string> names;
		for (int i = 0; i < 3; i++)
		{
			if (session.spell[0x29 + i] == 0xFF)
			{
				continue;
			}

			slots.emplace_back(i);
			names.emplace_back(effectName(i));
		}

		if (slots.size() == 1)
		{
			thenFn(slots[0]);
			return;
		}

		showList("Edit Effects", names, [slots, thenFn](int pick)
		{
			if (pick >= 0)
			{
				thenFn(slots[pick]);
			}
		});
	}

	void onEffects()
	{
		bool any = false;
		bool free = false;
		for (int i = 0; i < 3; i++)
		{
			if (session.spell[0x29 + i] == 0xFF)
			{
				free = true;
			}
			else
			{
				any = true;
			}
		}

		if (!any)
		{
			session.slot = 0;
			zeroSlotWords(0);
			pickEffect();
			return;
		}

		std::vector<std::string> names;
		std::vector<int> actions;
		if (free)
		{
			names.emplace_back("Add");
			actions.emplace_back(0);
		}

		names.emplace_back("Modify");
		actions.emplace_back(1);
		names.emplace_back("Delete");
		actions.emplace_back(2);
		showList("Edit Effects", names, [actions](int pick)
		{
			if (pick < 0)
			{
				return;
			}

			const int action = actions[pick];
			if (action == 0)
			{
				for (int i = 0; i < 3; i++)
				{
					if (session.spell[0x29 + i] == 0xFF)
					{
						session.slot = i;
						zeroSlotWords(i);
						pickEffect();
						return;
					}
				}

				return;
			}

			chooseSlot([action](int slot)
			{
				session.slot = slot;
				if (action == 2)
				{
					session.costs[slot] = 0;
					session.lowest[slot] = 0;
					emptySlot(slot);
					zeroSlotWords(slot);

					const bool anyRemaining = (session.spell[0x29] != 0xFF) || (session.spell[0x2A] != 0xFF) || (session.spell[0x2B] != 0xFF);
					if (!anyRemaining)
					{
						session.spell[0x24] = 0;
						session.spell[0x25] = 0;
					}
					return;
				}

				loadFactorsAndForm();
			});
		});
	}

	void onTarget()
	{
		const std::pair<uint16_t, bool> lowest = lowestTarget();
		if (lowest.second || (lowest.first > 4))
		{
			return;
		}

		const int first = lowest.first;
		std::vector<std::string> names;
		for (int i = first; i < 5; i++)
		{
			names.emplace_back(nthString(0x5691, i));
		}

		showList("Target", names, [first](int pick)
		{
			if (pick < 0)
			{
				return;
			}

			session.spell[0x24] = static_cast<uint8_t>(first + pick);
		});
	}

	void onElement()
	{
		noElement();
		if (elementLocked())
		{
			return;
		}

		std::vector<std::string> names;
		for (int i = 0; i < 5; i++)
		{
			names.emplace_back(nthString(0x566F, i));
		}

		showList("Element", names, [](int pick)
		{
			if (pick < 0)
			{
				return;
			}

			session.spell[0x26] = static_cast<uint8_t>(pick);
		});
	}

	void onNew()
	{
		showList(dstr(0x4B50), { "Yes", "No" }, [](int pick)
		{
			if (pick == 0)
			{
				clearSpell();
			}
		});
	}

	void onBuy()
	{
		if (session.spell[0x34] == 0)
		{
			say(dstr(0x5AAB), nullptr);
			return;
		}

		if ((session.spell[0x29] == 0xFF) && (session.spell[0x2A] == 0xFF) && (session.spell[0x2B] == 0xFF))
		{
			say(dstr(0x5AC6), nullptr);
			return;
		}

		const uint16_t cost = spellCost().first;
		setSpellWord(0x32, cost);
		const uint16_t price = static_cast<uint16_t>(cost + cost);
		Player &player = GameWorldUI::state.game->player;
		if (player.gold < static_cast<int>(price))
		{
			say(dstr(0x5A4F), nullptr);
			return;
		}

		int found = -1;
		for (int i = 0; i < Player::CustomSpellCount; i++)
		{
			if (player.customSpells[i].name[0] == '\0')
			{
				found = i;
				break;
			}
		}

		if (found < 0)
		{
			say(dstr(0x5A8A), []()
			{
				clearSpell();
				redraw();
			});
			return;
		}

		player.gold -= price;
		player.customSpells[found].init(session.spell);
		player.customSpellKnown[found] = true;
		player.selectedSpellIndex = Player::StandardSpellCount + found;
		say(dstr(0x5A1E), []()
		{
			clearSpell();
			redraw();
		});
	}

	void leave()
	{
		session.typing = false;
		session.formOpen = false;
		session.listOpen = false;
		Game &game = *GameWorldUI::state.game;
		game.inputManager.setTextInputMode(false);
		game.uiManager.clearContextElements(GameWorldUI::state.spellmakerContextInstID, game.inputManager, game.renderer);
		game.uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, false);
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuild);
	}

	void stepControl(int index, bool down)
	{
		if ((index < 0) || (index >= static_cast<int>(session.controls.size())))
		{
			return;
		}

		const Control &control = session.controls[index];
		uint16_t value = fieldWord(control.field);
		if (control.lo < 0)
		{
			const uint16_t bit = static_cast<uint16_t>(control.hi);
			value = (control.link >= 0) ? static_cast<uint16_t>(value & static_cast<uint16_t>(~bit)) : static_cast<uint16_t>(value | bit);
			setFieldWord(control.field, value);
		}
		else
		{
			int next = static_cast<int16_t>(value);
			next += down ? -control.step : control.step;
			if ((next < control.lo) || (next > control.hi))
			{
				return;
			}

			if (control.link != 0)
			{
				const int otherIndex = index + control.link;
				if ((otherIndex >= 0) && (otherIndex < static_cast<int>(session.controls.size())))
				{
					const Control &other = session.controls[otherIndex];
					const int16_t otherValue = static_cast<int16_t>(fieldWord(other.field));
					if (control.link >= 0)
					{
						if (next >= otherValue)
						{
							setFieldWord(other.field, static_cast<uint16_t>(next));
						}
					}
					else if (next < otherValue)
					{
						setFieldWord(other.field, static_cast<uint16_t>(next));
					}
				}
			}

			setFieldWord(control.field, static_cast<uint16_t>(next));
		}

		runCostFunction();
		session.shownCost = shownEffectCost();
		redraw();
	}

	void redraw()
	{
		Game &game = *GameWorldUI::state.game;
		UiManager &uiManager = game.uiManager;
		Renderer &renderer = game.renderer;
		uiManager.clearContextElements(GameWorldUI::state.spellmakerContextInstID, game.inputManager, renderer);
		session.elementSerial = 0;

		const TextureAsset picture(session.viewing ? "CHARSPEL.IMG" : "SPELLMKR.IMG");
		const UiTextureID pictureId = uiManager.getOrAddTexture(picture, picture, game.textureManager, renderer);
		UiElementInitInfo pictureElement;
		pictureElement.name = "SpellmakerPicture";
		pictureElement.position = Int2(0, 0);
		pictureElement.pivotType = UiPivotType::TopLeft;
		uiManager.createImage(pictureElement, pictureId, GameWorldUI::state.spellmakerContextInstID, renderer);

		const Player &player = game.player;
		const int spellLevel = std::max(player.level, 1);
		uint16_t baseCost = 0;
		uint16_t castCost = 0;
		if (session.viewing)
		{
			baseCost = static_cast<uint16_t>(session.spell[50] | (session.spell[51] << 8));
			castCost = static_cast<uint16_t>(baseCost / spellLevel);
		}
		else
		{
			const std::pair<uint16_t, uint16_t> cost = spellCost();
			baseCost = cost.first;
			castCost = cost.second;
		}

		addText(uiManager, renderer, 0x2D, 0x17, player.firstName, TextAlignment::TopLeft);
		addText(uiManager, renderer, 0xF0, 0x17, std::to_string(std::max(player.gold, 0)), TextAlignment::TopLeft);
		addText(uiManager, renderer, 0x2E, 0x21, std::to_string(spellLevel), TextAlignment::TopLeft);
		addText(uiManager, renderer, 0xFA, 0x21, std::to_string(static_cast<uint16_t>(baseCost + baseCost)), TextAlignment::TopLeft);
		addText(uiManager, renderer, 0x104, 0x3B, std::to_string(castCost), TextAlignment::TopLeft);
		const std::string spellName(reinterpret_cast<const char*>(session.spell + 0x34));
		if (session.typing || !spellName.empty())
		{
			addText(uiManager, renderer, 0x45, 0x2F, spellName.empty() ? std::string(" ") : spellName, TextAlignment::TopLeft, session.typing);
		}
		addText(uiManager, renderer, 0xF4, 0x30, nthString(0x566F, session.spell[0x26]), TextAlignment::TopLeft);
		addText(uiManager, renderer, 0x32, 0x3B, nthString(0x5691, session.spell[0x24]), TextAlignment::TopLeft);

		int lineY = 0x52;
		for (int i = 0; i < 3; i++)
		{
			if (session.spell[0x29 + i] == 0xFF)
			{
				continue;
			}

			addText(uiManager, renderer, 0x12, lineY, effectName(i), TextAlignment::TopLeft);
			lineY += 0x0A;
			const int description = descriptionIndex(i);
			if ((description >= 0) && (description < static_cast<int>(session.descriptions.size())))
			{
				for (const std::string &line : session.descriptions[description])
				{
					addText(uiManager, renderer, 0x12, lineY, applyCodes(line, i), TextAlignment::TopLeft);
					lineY += 0x0A;
				}
			}
		}

		UiTextureID formTexture = -1;
		if (session.formOpen)
		{
			const TextureAsset formAsset(session.formImage);
			formTexture = uiManager.getOrAddTexture(formAsset, picture, game.textureManager, renderer);
			if (formTexture < 0)
			{
				session.formOpen = false;
			}
		}

		if (session.formOpen)
		{
			const std::optional<Int2> dims = renderer.tryGetUiTextureDims(formTexture);
			session.formW = dims.has_value() ? dims->x : 0;
			session.formH = dims.has_value() ? dims->y : 0;
			session.formX = 0xA0 - (session.formW / 2);
			session.formY = 0x64 - (session.formH / 2);
			UiElementInitInfo formElement;
			formElement.name = "SpellmakerForm";
			formElement.position = Int2(session.formX, session.formY);
			formElement.pivotType = UiPivotType::TopLeft;
			formElement.drawOrder = 4;
			uiManager.createImage(formElement, formTexture, GameWorldUI::state.spellmakerContextInstID, renderer);
			const Color formText(255, 255, 255);
			const Color fieldText(12, 8, 4);
			addText(uiManager, renderer, session.formX + (session.formW / 2), session.formY + 6, session.formTitle, TextAlignment::MiddleCenter, false, 6, &formText);
			addText(uiManager, renderer, session.formX + session.costX, session.formY + session.costY, session.shownCost, TextAlignment::TopLeft, false, 6, &formText);

			for (int i = 0; i < static_cast<int>(session.controls.size()); i++)
			{
				const Control &control = session.controls[i];
				if (control.lo >= 0)
				{
					const std::string value = std::to_string(fieldWord(control.field));
					const int dx = (control.hi > 100) ? 0x1D : 0x0C;
					addText(uiManager, renderer, session.formX + control.textX + dx, session.formY + control.textY + 1, value, TextAlignment::TopRight, false, 6, &fieldText);
				}
				else
				{
					const bool set = (fieldWord(control.field) & static_cast<uint16_t>(control.hi)) != 0;
					const bool selected = set == (control.link < 0);
					if (selected)
					{
						addText(uiManager, renderer, session.formX + control.x + 2, session.formY + control.y + 2, "X", TextAlignment::TopLeft, false, 6, &formText);
					}
				}

				addButton(uiManager, session.formX + control.x, session.formY + control.y, 10, 14, MouseButtonTypeFlags(MouseButtonType::Left), [i]()
				{
					const Int2 mouse = GameWorldUI::state.game->window.nativeToOriginal(GameWorldUI::state.game->inputManager.getMousePosition());
					const Control &control = session.controls[i];
					const bool down = (mouse.y - session.formY - control.y) > 5;
					stepControl(i, down);
				});
			}

			addButton(uiManager, session.formX + session.doneX0, session.formY + session.doneY0,
				(session.doneX1 - session.doneX0) + 1, (session.doneY1 - session.doneY0) + 1,
				MouseButtonTypeFlags(MouseButtonType::Left), []()
			{
				session.formOpen = false;
				redraw();
			});
			addButton(uiManager, 0, 0, ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT, MouseButtonTypeFlags(MouseButtonType::Right), []()
			{
				session.formOpen = false;
				redraw();
			});
		}
		else
		{
			const int regions[7][4] =
			{
				{ 0x45, 0x31, 0xC8, 0x39 },
				{ 0x12, 0x48, 0x34, 0x4F },
				{ 0x12, 0x3C, 0x31, 0x45 },
				{ 0xCB, 0x31, 0xF2, 0x38 },
				{ 0x0A, 0xBC, 0x35, 0xC5 },
				{ 0xCA, 0xBC, 0xF3, 0xC5 },
				{ 0x11F, 0xBC, 0x131, 0xC5 }
			};
			if (session.viewing)
			{
				addButton(uiManager, 0x45, 0x30, 0x3F, 0x0A, MouseButtonTypeFlags(MouseButtonType::Left), []()
				{
					session.typing = true;
					GameWorldUI::state.game->inputManager.setTextInputMode(true);
					redraw();
				});
				addButton(uiManager, 0x00, 0xB8, 0x3D, 0x0E, MouseButtonTypeFlags(MouseButtonType::Left), []()
				{
					storeViewedName();
					if (session.pageMark + 1 >= static_cast<int>(session.pageOrder.size()))
					{
						return;
					}

					session.pageMark++;
					loadViewedSpell();
					redraw();
				});
				addButton(uiManager, 0x62, 0xB8, 0x44, 0x0E, MouseButtonTypeFlags(MouseButtonType::Left), []()
				{
					storeViewedName();
					if (session.pageMark <= 0)
					{
						return;
					}

					session.pageMark--;
					loadViewedSpell();
					redraw();
				});
				addButton(uiManager, 0xCE, 0xB8, 0x36, 0x0E, MouseButtonTypeFlags(MouseButtonType::Left), []()
				{
					storeViewedName();
					if (session.pageOrder.empty())
					{
						return;
					}

					const int spellIndex = session.pageOrder[session.pageMark];
					const std::string spellName = GameWorldUI::state.game->player.getSpellDisplayName(spellIndex);
					showList("Delete " + spellName + "?", { "Yes", "No" }, [spellIndex](int pick)
					{
						if (pick != 0)
						{
							return;
						}

						Player &player = GameWorldUI::state.game->player;
						if (spellIndex >= Player::StandardSpellCount)
						{
							const int slot = spellIndex - Player::StandardSpellCount;
							player.customSpellKnown[slot] = false;
							player.customSpells[slot].name[0] = '\0';
						}
						else
						{
							player.knownSpells[spellIndex] = false;
							player.standardSpellRenamed[spellIndex] = false;
							player.standardSpellNames[spellIndex][0] = '\0';
						}

						session.pageOrder.erase(session.pageOrder.begin() + session.pageMark);
						if (player.selectedSpellIndex == spellIndex)
						{
							player.selectedSpellIndex = session.pageOrder.empty() ? -1 : session.pageOrder[std::min(session.pageMark, static_cast<int>(session.pageOrder.size()) - 1)];
						}

						if (session.pageOrder.empty())
						{
							leavePage();
							return;
						}

						session.pageMark = std::min(session.pageMark, static_cast<int>(session.pageOrder.size()) - 1);
						loadViewedSpell();
					});
				});
				addButton(uiManager, 0x118, 0xB8, 0x28, 0x0E, MouseButtonTypeFlags(MouseButtonType::Left), leavePage);
				addButton(uiManager, 0, 0, ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT, MouseButtonTypeFlags(MouseButtonType::Right), leavePage);
			}
			else
			{
				const std::function<void()> actions[7] = { []()
				{
					session.typing = true;
					GameWorldUI::state.game->inputManager.setTextInputMode(true);
					redraw();
				}, onEffects, onTarget, onElement, onNew, onBuy, leave };
				for (int i = 0; i < 7; i++)
				{
					const int x0 = regions[i][0];
					const int y0 = regions[i][1];
					const int x1 = regions[i][2];
					const int y1 = regions[i][3];
					addButton(uiManager, x0, y0, (x1 - x0) + 1, y1 - y0, MouseButtonTypeFlags(MouseButtonType::Left), actions[i]);
				}

				addButton(uiManager, 0, 0, ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT, MouseButtonTypeFlags(MouseButtonType::Right), leave);
			}
		}

		uiManager.addInputActionListener(InputActionName::Back, [](const InputActionCallbackValues &values)
		{
			if (!values.performed)
			{
				return;
			}

			if (session.typing)
			{
				session.typing = false;
				GameWorldUI::state.game->inputManager.setTextInputMode(false);
				storeViewedName();
				redraw();
				return;
			}

			if (session.viewing)
			{
				leavePage();
				return;
			}

			if (session.formOpen)
			{
				session.formOpen = false;
				redraw();
				return;
			}

			leave();
		}, SpellmakerContextName, game.inputManager);
		uiManager.addInputActionListener(InputActionName::Accept, [](const InputActionCallbackValues &values)
		{
			if (values.performed && session.typing)
			{
				session.typing = false;
				GameWorldUI::state.game->inputManager.setTextInputMode(false);
				storeViewedName();
				redraw();
			}
		}, SpellmakerContextName, game.inputManager);
		uiManager.addInputActionListener(InputActionName::Backspace, [](const InputActionCallbackValues &values)
		{
			if (!values.performed || !session.typing)
			{
				return;
			}

			std::string name(reinterpret_cast<const char*>(session.spell + 0x34));
			if (TextEntry::backspace(name))
			{
				std::fill(session.spell + 0x34, session.spell + 0x54, static_cast<uint8_t>(0));
				for (size_t i = 0; i < name.size(); i++)
				{
					session.spell[0x34 + i] = static_cast<uint8_t>(name[i]);
				}

				redraw();
			}
		}, SpellmakerContextName, game.inputManager);
		uiManager.addTextInputListener([](const std::string_view text)
		{
			if (!session.typing)
			{
				return;
			}

			std::string name(reinterpret_cast<const char*>(session.spell + 0x34));
			const bool changed = TextEntry::append(name, text, [](char c)
			{
				return (c >= 32) && (c <= 126);
			}, 31);
			if (!changed)
			{
				return;
			}

			std::fill(session.spell + 0x34, session.spell + 0x54, static_cast<uint8_t>(0));
			for (size_t i = 0; i < name.size(); i++)
			{
				session.spell[0x34 + i] = static_cast<uint8_t>(name[i]);
			}

			redraw();
		}, SpellmakerContextName, game.inputManager);
		uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, true);
	}

	void copySpellBytes(const ArenaTypes::SpellData &spell)
	{
		std::fill(session.spell, session.spell + 0x55, static_cast<uint8_t>(0));
		for (int i = 0; i < 6; i++)
		{
			for (int j = 0; j < 3; j++)
			{
				const uint16_t value = spell.params[i][j];
				const int at = (i * 6) + (j * 2);
				session.spell[at] = static_cast<uint8_t>(value & 0xFF);
				session.spell[at + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
			}
		}

		session.spell[36] = spell.targetType;
		session.spell[37] = spell.unknown;
		session.spell[38] = spell.element;
		session.spell[39] = static_cast<uint8_t>(spell.flags & 0xFF);
		session.spell[40] = static_cast<uint8_t>((spell.flags >> 8) & 0xFF);
		for (int i = 0; i < 3; i++)
		{
			session.spell[41 + i] = spell.effects[i];
			session.spell[44 + i] = spell.subEffects[i];
			session.spell[47 + i] = spell.affectedAttributes[i];
		}

		session.spell[50] = static_cast<uint8_t>(spell.cost & 0xFF);
		session.spell[51] = static_cast<uint8_t>((spell.cost >> 8) & 0xFF);
		for (int i = 0; i < 33; i++)
		{
			session.spell[52 + i] = static_cast<uint8_t>(spell.name[i]);
		}
	}

	void loadViewedSpell()
	{
		if ((session.pageMark < 0) || (session.pageMark >= static_cast<int>(session.pageOrder.size())))
		{
			return;
		}

		const Player &player = GameWorldUI::state.game->player;
		const int spellIndex = session.pageOrder[session.pageMark];
		const ArenaTypes::SpellData &spell = (spellIndex >= Player::StandardSpellCount)
			? player.customSpells[spellIndex - Player::StandardSpellCount]
			: BinaryAssetLibrary::getInstance().getStandardSpells()[spellIndex];
		copySpellBytes(spell);
		if (spellIndex < Player::StandardSpellCount)
		{
			const std::string name = player.getSpellDisplayName(spellIndex);
			std::fill(session.spell + 0x34, session.spell + 0x55, static_cast<uint8_t>(0));
			for (size_t i = 0; (i < name.size()) && (i < 32); i++)
			{
				session.spell[0x34 + i] = static_cast<uint8_t>(name[i]);
			}
		}
	}

	void storeViewedName()
	{
		if (!session.viewing || (session.pageMark < 0) || (session.pageMark >= static_cast<int>(session.pageOrder.size())))
		{
			return;
		}

		const int spellIndex = session.pageOrder[session.pageMark];
		const std::string name(reinterpret_cast<const char*>(session.spell + 0x34));
		GameWorldUI::state.game->player.setSpellDisplayName(spellIndex, name);
	}

	void releaseOwnedSpellContexts(Game &game)
	{
		if (session.ownedSpellContext && (GameWorldUI::state.spellmakerContextInstID >= 0))
		{
			game.uiManager.freeContext(GameWorldUI::state.spellmakerContextInstID, game.inputManager, game.renderer);
			GameWorldUI::state.spellmakerContextInstID = -1;
		}

		if (session.ownedLootContext && (GameWorldUI::state.lootPopUpContextInstID >= 0))
		{
			game.uiManager.freeContext(GameWorldUI::state.lootPopUpContextInstID, game.inputManager, game.renderer);
			GameWorldUI::state.lootPopUpContextInstID = -1;
		}

		session.ownedSpellContext = false;
		session.ownedLootContext = false;
	}

	void ensureSpellPageContexts(Game &game)
	{
		UiManager &uiManager = game.uiManager;
		if (GameWorldUI::state.spellmakerContextInstID < 0)
		{
			UiContextInitInfo spellContext;
			spellContext.name = SpellmakerContextName;
			spellContext.drawOrder = 3;
			GameWorldUI::state.spellmakerContextInstID = uiManager.createContext(spellContext);
			uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, false);
			session.ownedSpellContext = true;
		}

		if (GameWorldUI::state.lootPopUpContextInstID < 0)
		{
			UiContextInitInfo listContext;
			listContext.name = LootContextName;
			listContext.drawOrder = 4;
			GameWorldUI::state.lootPopUpContextInstID = uiManager.createContext(listContext);
			uiManager.setContextEnabled(GameWorldUI::state.lootPopUpContextInstID, false);
			session.ownedLootContext = true;
		}
	}

	void leavePage()
	{
		storeViewedName();
		session.viewing = false;
		session.pageClosed = true;
		session.typing = false;
		session.formOpen = false;
		session.listOpen = false;
		Game &game = *GameWorldUI::state.game;
		game.inputManager.setTextInputMode(false);
		if (GameWorldUI::state.spellmakerContextInstID >= 0)
		{
			game.uiManager.clearContextElements(GameWorldUI::state.spellmakerContextInstID, game.inputManager, game.renderer);
			game.uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, false);
		}

		releaseOwnedSpellContexts(game);
		CharacterEquipmentUI::showSpellbook();
	}

	bool loadImage()
	{
		if (session.ready)
		{
			return true;
		}

		ExeUnpacker exe;
		if (!exe.init(ExeData::CD_VERSION_EXE_FILENAME.c_str()))
		{
			DebugLogError("Spellmaker could not unpack ACD.EXE.");
			return false;
		}

		const Span<const uint8_t> bytes = exe.getData();
		session.image.assign(bytes.begin(), bytes.end());
		if (dstr(0x52C1) != "Cause")
		{
			DebugLogError("Spellmaker effect names were not found in ACD.EXE.");
			session.image.clear();
			return false;
		}

		IMGFile picture;
		if (picture.init("SPELLMKR.IMG") && (picture.getPalette() != nullptr))
		{
			session.ink = (*picture.getPalette())[0xA0];
		}

		loadDescriptions();
		session.ready = true;
		return true;
	}
}

void SpellmakerUi::open(Game &game)
{
	if (!loadImage())
	{
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuild);
		return;
	}

	clearSpell();
	session.viewing = false;
	session.pageClosed = false;
	session.typing = false;
	session.formOpen = false;
	session.listOpen = false;
	game.inputManager.setTextInputMode(false);
	GameWorldUI::onPauseChanged(true);
	redraw();
}

void SpellmakerUi::openSpellPage(Game &game, int spellIndex)
{
	if (!loadImage())
	{
		CharacterEquipmentUI::showItemDetail("The spellbook could not be opened.", Color(48, 24, 8));
		return;
	}

	const Player &player = game.player;
	struct NamedSpell
	{
		int index;
		std::string name;
	};

	std::vector<NamedSpell> known;
	for (int i = 0; i < Player::StandardSpellCount; i++)
	{
		if (!player.knownSpells[i])
		{
			continue;
		}

		const std::string name = player.getSpellDisplayName(i);
		if (!name.empty())
		{
			known.push_back(NamedSpell { i, name });
		}
	}

	for (int i = 0; i < Player::CustomSpellCount; i++)
	{
		if (!player.customSpellKnown[i])
		{
			continue;
		}

		const std::string name = player.getSpellDisplayName(Player::StandardSpellCount + i);
		if (!name.empty())
		{
			known.push_back(NamedSpell { Player::StandardSpellCount + i, name });
		}
	}

	std::sort(known.begin(), known.end(), [](const NamedSpell &a, const NamedSpell &b)
	{
		const size_t count = std::min(a.name.size(), b.name.size());
		for (size_t i = 0; i < count; i++)
		{
			const int left = std::tolower(static_cast<unsigned char>(a.name[i]));
			const int right = std::tolower(static_cast<unsigned char>(b.name[i]));
			if (left != right)
			{
				return left < right;
			}
		}

		return a.name.size() < b.name.size();
	});

	session.pageOrder.clear();
	session.pageMark = 0;
	for (int i = 0; i < static_cast<int>(known.size()); i++)
	{
		session.pageOrder.push_back(known[i].index);
		if (known[i].index == spellIndex)
		{
			session.pageMark = i;
		}
	}

	if (session.pageOrder.empty())
	{
		CharacterEquipmentUI::showItemDetail("You do not know any spells.", Color(48, 24, 8));
		return;
	}

	session.viewing = true;
	session.pageClosed = false;
	session.typing = false;
	session.formOpen = false;
	session.listOpen = false;
	ensureSpellPageContexts(game);
	loadViewedSpell();
	game.inputManager.setTextInputMode(false);
	redraw();
}

void SpellmakerUi::closeSpellPage()
{
	if (!session.viewing && !session.ownedSpellContext && !session.ownedLootContext)
	{
		return;
	}

	session.viewing = false;
	session.pageClosed = true;
	session.typing = false;
	session.formOpen = false;
	session.listOpen = false;
	if (GameWorldUI::state.game == nullptr)
	{
		session.ownedSpellContext = false;
		session.ownedLootContext = false;
		return;
	}

	Game &game = *GameWorldUI::state.game;
	game.inputManager.setTextInputMode(false);
	if (GameWorldUI::state.spellmakerContextInstID >= 0)
	{
		game.uiManager.clearContextElements(GameWorldUI::state.spellmakerContextInstID, game.inputManager, game.renderer);
		game.uiManager.setContextEnabled(GameWorldUI::state.spellmakerContextInstID, false);
	}

	releaseOwnedSpellContexts(game);
}

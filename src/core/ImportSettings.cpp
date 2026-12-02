//
//	core/ImportSettings.cpp
//
//	JSON で渡された取り込み設定の上書きの実装（意図は core/ImportSettings.h 参照）。
//	【SDK 非依存】ここでは VectorWorks SDK を include しない。
//

#include "core/ImportSettings.h"
#include "core/ImportOptions.h"
#include "core/Json.h"

#include <string>
#include <vector>

namespace HomeskzIfcImport::core
{
	namespace
	{
		// 名前に混ざってはいけないもの（改行）を取り除き、前後の空白を削る。シンボル名・
		// スタイル名・寸法規格の名前は 1 行なので、改行や前後の空白は渡す側の書き損じである。
		std::string sanitize(const std::string& value)
		{
			std::string out;
			out.reserve(value.size());
			for (const char c : value)
			{
				if (c != '\n' && c != '\r')
					out += c;
			}
			const std::string::size_type b = out.find_first_not_of(" \t");
			if (b == std::string::npos)
				return "";
			const std::string::size_type e = out.find_last_not_of(" \t");
			return out.substr(b, e - b + 1);
		}

		// 10 進の整数（負・桁あふれ・数字以外は fallback）。**例外を投げない**。
		int parseInt(const std::string& value, int fallback)
		{
			if (value.empty())
				return fallback;
			int result = 0;
			for (const char c : value)
			{
				if (c < '0' || c > '9')
					return fallback;
				if (result > 214748363) // これ以上進めると int があふれる
					return fallback;
				result = result * 10 + (c - '0');
			}
			return result;
		}

		// 文字列の配列（配列でない・文字列でない要素があれば false）。
		bool stringList(const Json& value, std::vector<std::string>& out)
		{
			if (!value.isArray())
				return false;
			out.clear();
			for (const Json& item : value.items())
			{
				if (item.kind() != Json::Kind::String)
					return false;
				out.push_back(item.asString());
			}
			return true;
		}

		// 表示名から役割を引く（無ければ false）。
		bool roleByLabel(const std::string& label, SymbolRole& out)
		{
			for (const SymbolRoleInfo& info : symbolRoles())
			{
				if (label == info.label)
				{
					out = info.role;
					return true;
				}
			}
			return false;
		}

		// 役割の表示名の一覧（理由の文言に添える）。
		std::string roleLabels()
		{
			std::string text;
			for (const SymbolRoleInfo& info : symbolRoles())
			{
				if (!text.empty())
					text += " / ";
				text += info.label;
			}
			return text;
		}

		bool applySymbols(const Json& symbols, ImportOptions& options, std::string& error)
		{
			if (!symbols.isObject())
			{
				error = "settings.symbols はオブジェクトで渡してください";
				return false;
			}
			for (const auto& [label, value] : symbols.members())
			{
				SymbolRole role = SymbolRole::AnchorBoltM12;
				if (!roleByLabel(label, role))
				{
					error = "settings.symbols に知らない役割があります（" + label +
							"。使えるのは " + roleLabels() + "）";
					return false;
				}
				if (value.kind() == Json::Kind::String)
				{
					const std::string name = sanitize(value.asString());
					if (!name.empty())
						options.setSymbol(role, name);
					options.setEnabled(role, !name.empty());
				}
				else if (value.kind() == Json::Kind::Bool)
					options.setEnabled(role, value.asBool());
				else
				{
					error = "settings.symbols の値はシンボル名か true / false で渡してください（" +
							label + "）";
					return false;
				}
			}
			return true;
		}

		bool applyMergeLevels(const Json& levels, ImportOptions& options, std::string& error)
		{
			std::vector<std::string> keys;
			if (!stringList(levels, keys))
			{
				error = "settings.merge_levels は \"<階の番号>:<高さ mm>\" の配列で渡してください";
				return false;
			}
			options.mergedPlanLevels.clear();
			for (const std::string& key : keys)
			{
				const std::string::size_type colon = key.find(':');
				const int story =
					colon == std::string::npos ? -1 : parseInt(sanitize(key.substr(0, colon)), -1);
				const int height =
					colon == std::string::npos ? -1 : parseInt(sanitize(key.substr(colon + 1)), -1);
				if (story < 0 || height < 0)
				{
					error = "settings.merge_levels の値を読めません（" + key +
							"。\"<階の番号>:<高さ mm>\" で渡してください）";
					return false;
				}
				options.setMergeWithPrevious(PlanLevelKey{story, height}, true);
			}
			return true;
		}

		bool applyRafter(const Json& rafter, ImportOptions& options, std::string& error)
		{
			if (!rafter.isObject())
			{
				error = "settings.rafter は { \"width\": mm, \"height\": mm } で渡してください";
				return false;
			}
			double width = options.rafterWidth;
			double height = options.rafterHeight;
			for (const auto& [key, value] : rafter.members())
			{
				if ((key != "width" && key != "height") || value.kind() != Json::Kind::Number ||
					!isValidRafterSize(value.asNumber()))
				{
					error = "settings.rafter の値を読めません（" + key +
							"。width / height を mm の正の数で渡してください）";
					return false;
				}
				if (key == "width")
					width = value.asNumber();
				else
					height = value.asNumber();
			}
			options.setRafterSize(width, height);
			return true;
		}
	} // namespace

	bool applyImportSettings(const Json& settings, ImportOptions& options, std::string& error)
	{
		if (settings.isNull())
			return true;
		if (!settings.isObject())
		{
			error = "settings はオブジェクトで渡してください";
			return false;
		}
		for (const auto& [key, value] : settings.members())
		{
			bool ok = true;
			if (key == "symbols")
				ok = applySymbols(value, options, error);
			else if (key == "title_block" || key == "dimension")
			{
				if (value.kind() != Json::Kind::String)
				{
					error = "settings." + key + " は文字列で渡してください（空＝" +
							(key == "title_block" ? "置かない" : "入れない") + "）";
					return false;
				}
				if (key == "title_block")
					options.setTitleBlockStyle(sanitize(value.asString()));
				else
					options.setDimensionStandard(sanitize(value.asString()));
			}
			else if (key == "merge_levels")
				ok = applyMergeLevels(value, options, error);
			else if (key == "skip_sections")
			{
				std::vector<std::string> numbers;
				if (!stringList(value, numbers))
				{
					error = "settings.skip_sections は図番（文字列）の配列で渡してください";
					return false;
				}
				options.setSkippedSections(numbers);
			}
			else if (key == "rafter")
				ok = applyRafter(value, options, error);
			else
			{
				error = "settings に知らない項目があります（" + key +
						"。使えるのは symbols / title_block / dimension / merge_levels / "
						"skip_sections / rafter）";
				return false;
			}
			if (!ok)
				return false;
		}
		return true;
	}
} // namespace HomeskzIfcImport::core

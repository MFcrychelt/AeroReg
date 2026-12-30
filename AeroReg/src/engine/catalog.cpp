#include "catalog.h"
#include "engine_utils.h"
#include "exceptions.h"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace aeroreg {

namespace {

RegValueType ParseValueType(const std::string& typeStr)
{
    if (typeStr == "REG_SZ") return RegValueType::String;
    if (typeStr == "REG_EXPAND_SZ") return RegValueType::ExpandString;
    return RegValueType::Dword;
}

}

// Загрузка каталога из JSON-файла
std::wstring JsonKeyCatalog::DefaultCatalogPath()
{
    return ResolveAppAssetPath(L"Assets\\catalog.json");
}

JsonKeyCatalog::JsonKeyCatalog(std::wstring jsonPath)
{
    LoadFromFile(jsonPath);
    BuildIndex();
}

void JsonKeyCatalog::LoadFromFile(const std::wstring& jsonPath)
{
    std::ifstream file(std::filesystem::path(jsonPath), std::ios::binary);
    if (!file.is_open()) {
        throw CatalogLoadException(L"Не удалось открыть файл каталога:\n" + jsonPath);
    }

    nlohmann::json root;
    try {
        file >> root;
    } catch (const std::exception& ex) {
        throw CatalogLoadException(L"Файл каталога повреждён (некорректный JSON):\n" + Utf8ToWide(ex.what()));
    }

    if (!root.contains("categories") || !root["categories"].is_array()) {
        throw CatalogLoadException(L"В файле catalog.json отсутствует массив categories.");
    }

    for (const auto& jCat : root["categories"]) {
        KeyCategory cat;
        cat.id = Utf8ToWide(jCat.value("id", std::string{}));
        cat.name = Utf8ToWide(jCat.value("name", std::string{}));
        cat.isSecurityBlock = jCat.value("isSecurityBlock", false);

        if (jCat.contains("keys") && jCat["keys"].is_array()) {
            for (const auto& jsonKey : jCat["keys"]) {
                KeyItem key;
                key.id = Utf8ToWide(jsonKey.value("id", std::string{}));
                key.name = Utf8ToWide(jsonKey.value("name", std::string{}));
                key.description = Utf8ToWide(jsonKey.value("description", std::string{}));
                key.docsUrl = Utf8ToWide(jsonKey.value("docsUrl", std::string{}));
                key.categoryId = Utf8ToWide(jsonKey.value("categoryId", std::string{}));
                key.isSecurityBlock = jsonKey.value("isSecurityBlock", false);
                key.severity = jsonKey.value("severity", 0);
                key.requiresReboot = jsonKey.value("requiresReboot", false);

                if (jsonKey.contains("rules") && jsonKey["rules"].is_array()) {
                    for (const auto& jRule : jsonKey["rules"]) {
                        RegRule rule;
                        rule.hive = Utf8ToWide(jRule.value("hive", std::string{}));
                        rule.keyPath = Utf8ToWide(jRule.value("keyPath", std::string{}));
                        rule.valueName = Utf8ToWide(jRule.value("valueName", std::string{}));
                        rule.valueType = ParseValueType(jRule.value("valueType", std::string{ "REG_DWORD" }));
                        rule.expectedData = Utf8ToWide(jRule.value("expectedData", std::string{}));
                        rule.defaultData = Utf8ToWide(jRule.value("defaultData", std::string{}));

                        if (jRule.contains("choices") && jRule["choices"].is_array()) {
                            for (const auto& jCh : jRule["choices"]) {
                                rule.choices.push_back({
                                    Utf8ToWide(jCh.value("value", std::string{})),
                                    Utf8ToWide(jCh.value("label", std::string{}))
                                });
                            }
                        }
                        key.rules.push_back(std::move(rule));
                    }
                }
                cat.keys.push_back(std::move(key));
            }
        }
        categories.push_back(std::move(cat));
    }
}

// Индексация параметров по ID для поиска за O(1)
void JsonKeyCatalog::BuildIndex()
{
    byId.clear();
    totalCount = securityCount = performanceCount = 0;

    for (const auto& cat : categories) {
        for (const auto& key : cat.keys) {
            byId.emplace(key.id, &key);
            ++totalCount;
            if (key.isSecurityBlock) ++securityCount;
            else ++performanceCount;
        }
    }
}

const KeyItem* JsonKeyCatalog::FindById(const std::wstring& id) const
{
    auto it = byId.find(id);
    return (it != byId.end()) ? it->second : nullptr;
}

}

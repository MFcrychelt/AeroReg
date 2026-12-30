#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include "engine_types.h"

namespace aeroreg {

class JsonKeyCatalog final : public ICatalogRepository {
public:
    explicit JsonKeyCatalog(std::wstring jsonPath = DefaultCatalogPath());

    static std::wstring DefaultCatalogPath();

    const std::vector<KeyCategory>& Categories() const override { return categories; }
    const KeyItem* FindById(const std::wstring& id) const override;

    size_t TotalCount() const override { return totalCount; }
    size_t SecurityCount() const override { return securityCount; }
    size_t PerformanceCount() const override { return performanceCount; }

private:
    void LoadFromFile(const std::wstring& jsonPath);
    void BuildIndex();

    std::vector<KeyCategory> categories;
    std::unordered_map<std::wstring, const KeyItem*> byId;
    size_t totalCount{ 0 };
    size_t securityCount{ 0 };
    size_t performanceCount{ 0 };
};

}

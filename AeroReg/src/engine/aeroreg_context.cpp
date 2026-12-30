#include "aeroreg_context.h"

namespace aeroreg {

AeroRegContext::AeroRegContext(std::wstring dataDir, std::wstring catalogPath)
    : registry()
    , diagnostics(registry)
    , catalog(std::move(catalogPath))
    , inspector(registry)
    , safetyPolicy(inspector)
    , journal(registry, std::move(dataDir))
    , engine(catalog, inspector, journal, registry, safetyPolicy)
    , session(catalog, inspector, journal, registry)
{
}

bool AeroRegContext::ExportHtmlAudit(const std::wstring& filePath, int securityScore) const
{
    HtmlAuditReportExporter exporter(catalog.Categories(), inspector, securityScore);
    return exporter.ExportToFile(filePath);
}

}

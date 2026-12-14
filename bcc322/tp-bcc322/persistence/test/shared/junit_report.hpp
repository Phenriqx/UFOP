/** Relatórios JUnit do runner de testes; não integra a biblioteca de produção. */
#ifndef GI_PERSISTENCE_JUNIT_REPORT_HPP
#define GI_PERSISTENCE_JUNIT_REPORT_HPP
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace pt {
struct ReportCase {
    std::string name;
    std::string file;
    double seconds = 0;
    std::optional<std::string> failure;
    bool unexpectedError = false;
};
/** Escapa atributos/conteúdo e remove controles proibidos em XML 1.0. */
inline std::string xmlEscape(const std::string& input) {
    std::string output;
    for (unsigned char c : input) {
        switch (c) {
            case '&':
                output += "&amp;";
                break;
            case '<':
                output += "&lt;";
                break;
            case '>':
                output += "&gt;";
                break;
            case '"':
                output += "&quot;";
                break;
            case '\'':
                output += "&apos;";
                break;
            case '\n':
                output += "&#10;";
                break;
            case '\r':
                output += "&#13;";
                break;
            case '\t':
                output += "&#9;";
                break;
            default:
                if (c >= 0x20) {
                    output += static_cast<char>(c);
                }
        }
    }
    return output;
}
inline std::string renderJUnit(const std::string& suite, const std::vector<ReportCase>& cases) {
    double elapsed = 0;
    std::size_t failures = 0, errors = 0;
    for (const ReportCase& item : cases) {
        elapsed += item.seconds;
        if (item.failure) {
            if (item.unexpectedError) {
                ++errors;
            } else {
                ++failures;
            }
        }
    }
    std::ostringstream xml;
    xml.imbue(std::locale::classic()); // Tempos sempre com ponto decimal.
    xml << std::fixed << std::setprecision(9);
    xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuites time=\"" << elapsed << "\">\n";
    xml << "<testsuite name=\"" << xmlEscape(suite) << "\" tests=\"" << cases.size() << "\" failures=\""
        << failures << "\" errors=\"" << errors << "\" time=\"" << elapsed << "\">\n";
    for (const ReportCase& item : cases) {
        // Prefixo distingue os casos repetidos intencionalmente pela DLL no GitLab.
        xml << "<testcase classname=\"persistence." << xmlEscape(suite) << "\" name=\""
            << xmlEscape(suite + "/" + item.name) << "\" file=\"" << xmlEscape(item.file) << "\" time=\""
            << item.seconds << "\">";
        if (item.failure) {
            const char* tag = "failure";
            if (item.unexpectedError) {
                tag = "error";
            }
            xml << '<' << tag << '>' << xmlEscape(*item.failure) << "</" << tag << '>';
        }
        xml << "</testcase>\n";
    }
    xml << "</testsuite>\n</testsuites>\n";
    return xml.str();
}
/** Falha de relatório também falha o runner, sem produzir sucesso silencioso. */
inline void writeJUnit(const std::filesystem::path& path, const std::string& suite,
                       const std::vector<ReportCase>& cases) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output << renderJUnit(suite, cases);
    output.close();
}
} // namespace pt
#endif

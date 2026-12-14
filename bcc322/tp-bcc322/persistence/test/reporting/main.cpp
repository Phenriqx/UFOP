// Fixture para verificar o próprio runner; falhas intencionais só são executadas
// pelo verificador em diretório temporário, fora dos artefatos reais do GitLab.
#include "../shared/test_support.hpp"
int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--fail") {
        return pt::run("Reporter fixture",
                       {{"falha com XML <&\"",
                         [] {
                             throw std::runtime_error("Esperado < real & outro\nlinha 2");
                         }},
                        {"excecao desconhecida",
                         [] {
                             throw 42;
                         }},
                        {"executado depois das falhas", [] {}}},
                       __FILE__);
    }
    return pt::run("Reporter fixture", {{"sucesso", [] {}}}, __FILE__);
}

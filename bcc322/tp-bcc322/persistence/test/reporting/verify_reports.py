"""Valida XML real e códigos de saída, sem bibliotecas Python externas."""
import os
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def main():
    reports = Path(os.environ.get("GI_TEST_REPORT_DIR", "bin/test-results"))
    expected = {"unit": 8, "contract": 9, "integration": 10,
                "functional": 6, "acceptance": 6, "dll": 16}
    names = set()
    for suite, count in expected.items():
        root = ET.parse(reports / f"{suite}.xml").getroot()
        cases = root.findall("./testsuite/testcase")
        check(len(cases) == count, f"Contagem inesperada: {suite}")
        check(float(root.attrib["time"]) >= 0, "Tempo total inválido")
        for case in cases:
            check(case.find("failure") is None and case.find("error") is None,
                  f"Falha inesperada em {suite}")
            identity = case.attrib["name"]
            check(identity not in names, f"Nome duplicado no GitLab: {identity}")
            names.add(identity)
            check(case.attrib["classname"], "Classe ausente")
            check(Path(case.attrib["file"]).is_file(), "Arquivo de origem ausente")
            check(float(case.attrib["time"]) >= 0, "Tempo de caso inválido")

    executable = Path("bin/persistence_report_fixture" + (".exe" if os.name == "nt" else "")).resolve()
    with tempfile.TemporaryDirectory(prefix="gi-junit-") as directory:
        environment = dict(os.environ, GI_TEST_REPORT_DIR=directory)
        result = subprocess.run([str(executable), "--fail"], env=environment,
                                capture_output=True, timeout=30)
        check(result.returncode == 1, "Runner deve falhar com casos reprovados")
        root = ET.parse(Path(directory) / "reporting.xml").getroot()
        suite = root.find("testsuite")
        cases = suite.findall("testcase")
        check(suite.attrib["failures"] == "1" and suite.attrib["errors"] == "1",
              "Falha e erro não foram classificados")
        check(len(cases) == 3 and cases[2].find("failure") is None,
              "Runner parou antes dos casos seguintes")
        check(cases[0].find("failure").text == "Esperado < real & outro\nlinha 2",
              "Caracteres especiais não sobreviveram ao XML")
        result = subprocess.run([str(executable)], env=environment,
                                capture_output=True, timeout=30)
        check(result.returncode == 0, "Runner aprovado deve retornar zero")
        check(len(ET.parse(Path(directory) / "reporting.xml").findall("./testsuite/testcase")) == 1,
              "Relatório anterior não foi substituído")
        blocked = Path(directory) / "not-a-directory"
        blocked.write_text("fixture", encoding="utf-8")
        environment["GI_TEST_REPORT_DIR"] = str(blocked)
        result = subprocess.run([str(executable)], env=environment,
                                capture_output=True, timeout=30)
        check(result.returncode == 1, "Falha ao gravar relatório não pode passar silenciosamente")
    print(f"JUnit: {len(names)} casos válidos, nomes únicos e comportamento de falha verificado")


if __name__ == "__main__":
    main()

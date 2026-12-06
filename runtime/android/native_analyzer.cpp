#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>
#include "analysis/basic_block_builder.h"
#include "analysis/call_graph_analyzer.h"
#include "analysis/function_analyzer.h"
#include "codegen/batch_recompiler.h"
#include "pe/pe_image.h"
#include "x86/decoder.h"

#ifndef PES17_BUILD_COMMIT
#define PES17_BUILD_COMMIT "local"
#endif
#ifndef PES17_BUILD_RUN_ID
#define PES17_BUILD_RUN_ID "local"
#endif

namespace pes17::android {
std::string analyzeExecutable(const std::string& executablePath, const std::string& outputDirectory) {
    std::ostringstream report;
    report << "PES 2017 NATIVE RECOMPILER\n"
           << "Pipeline nativo Android / ARM64\n"
           << "Build commit: " << PES17_BUILD_COMMIT << "\n"
           << "GitHub Actions run: " << PES17_BUILD_RUN_ID << "\n"
           << "Versão do analisador: 0.1.1\n"
           << "================================\n";
    PeImage image;
    if (!image.load(executablePath)) { report << "ERRO PE: " << image.error() << "\n"; return report.str(); }
    report << "PE: válido\nMachine: 0x" << std::hex << image.machine()
           << "\nImageBase: 0x" << image.imageBase() << "\nEntryPoint RVA: 0x"
           << image.entryPointRva() << std::dec << "\nSeções: " << image.sectionCount() << "\n";
    if (image.machine() != 0x014c || image.optionalMagic() != 0x10b) {
        report << "ERRO: esperado PE32 x86 (I386).\n"; return report.str();
    }
    x86::Decoder decoder;
    if (!decoder.valid()) { report << "ERRO: Capstone não inicializou o decoder x86-32.\n"; return report.str(); }
    const std::uint64_t entry = static_cast<std::uint64_t>(image.imageBase()) + image.entryPointRva();
    analysis::BasicBlockBuilder blockBuilder(image, decoder);
    analysis::FunctionAnalyzer functionAnalyzer(blockBuilder);
    // The entry point of a packed image is usually a stub that only reaches a
    // loader, so the named exports are used as extra roots: they lead into the
    // real code (and from there into the rest of the program by calls).
    std::vector<std::uint64_t> roots;
    roots.push_back(entry);
    for (const auto& exported : image.exports())
        roots.push_back(static_cast<std::uint64_t>(image.imageBase()) + exported.rva);
    report << "Exports nomeados: " << image.exports().size()
           << "\nSementes de análise: " << roots.size() << " (entry point + exports)\n";
    analysis::CallGraphAnalyzer graphBuilder(image, functionAnalyzer);
    const auto graph = graphBuilder.analyzeRoots(roots, 64, 3000);
    codegen::BatchRecompiler recompiler;
    const std::filesystem::path output(outputDirectory);
    std::error_code fsError;
    std::filesystem::create_directories(output, fsError);
    if (fsError) { report << "ERRO ao criar saída: " << fsError.message() << "\n"; return report.str(); }
    const auto batch = recompiler.run(graph, (output / "functions").string());
    const auto reportPath = output / "batch_report.txt";
    if (!recompiler.writeReport(batch, reportPath.string())) report << "AVISO: falha ao salvar batch_report.txt.\n";
    std::size_t instructions = 0, blocks = 0;
    for (const auto& [address, node] : graph.functions) {
        (void)address; blocks += node.function.blocks.size();
        for (const auto& [blockAddress, block] : node.function.blocks) { (void)blockAddress; instructions += block.instructions.size(); }
    }
    report << "\nANÁLISE REAL DO EXECUTÁVEL\nFunções encontradas: " << graph.functions.size()
           << "\nBlocos básicos: " << blocks << "\nInstruções x86 decodificadas: " << instructions
           << "\nChamadas não resolvidas: " << graph.unresolved.size()
           << "\n\nRECOMPILAÇÃO ESTÁTICA (x86 -> IR -> C++)\nFunções analisadas: " << batch.analyzed
           << "\nFontes C++ geradas: " << batch.generated << "\nFunções bloqueadas: " << batch.blocked
           << "\nRelatório: " << reportPath.string() << "\nFontes: " << (output / "functions").string()
           << "\n\nPróxima etapa: compilar as fontes geradas para ARM64 e integrá-las ao runtime.\n";
    if (!batch.blockers.empty()) {
        report << "\nPRINCIPAIS BLOQUEIOS\n"; std::size_t shown = 0;
        for (const auto& [reason, count] : batch.blockers) { report << count << " x " << reason << "\n"; if (++shown == 12) break; }
    }
    return report.str();
}
}

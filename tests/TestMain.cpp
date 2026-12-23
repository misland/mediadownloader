#include "Test.h"

#include <iostream>

void RunProgressParserTests();
void RunDownloadManagerTests();
void RunProbeTests();
void RunEditPlanTests();

int main() {
    try {
        RunProgressParserTests();
        RunDownloadManagerTests();
        RunProbeTests();
        RunEditPlanTests();
        std::cout << "All MediaDownloader core tests passed.\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}

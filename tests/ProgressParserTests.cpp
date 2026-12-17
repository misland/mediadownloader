#include "ProgressParser.h"
#include "Test.h"

#include <string>
#include <vector>

using namespace md;

void RunProgressParserTests() {
    const auto progress = ProgressParser::ParseProgressLine(
        "__MD_PROGRESS__downloading|1024|4096|NA|512.5|6");
    CHECK(progress.has_value());
    CHECK(progress->status == "downloading");
    CHECK(progress->downloadedBytes == 1024);
    CHECK(progress->totalKnown);
    CHECK(progress->totalBytes == 4096);
    CHECK(progress->speedBytesPerSecond == 512.5);
    CHECK(progress->etaSeconds == 6);

    const auto estimate = ProgressParser::ParseProgressLine(
        "__MD_PROGRESS__downloading|50.9|None|200|12.25|14.8");
    CHECK(estimate.has_value());
    CHECK(estimate->downloadedBytes == 50);
    CHECK(estimate->totalKnown);
    CHECK(estimate->totalBytes == 200);
    CHECK(estimate->etaSeconds == 14);

    const auto unknown = ProgressParser::ParseProgressLine(
        "__MD_PROGRESS__downloading|123|NA|None|NA|NA");
    CHECK(unknown.has_value());
    CHECK(!unknown->totalKnown);
    CHECK(unknown->totalBytes == 0);
    CHECK(unknown->speedBytesPerSecond == 0.0);
    CHECK(unknown->etaSeconds == -1);

    CHECK(!ProgressParser::ParseProgressLine("[download] 10%").has_value());
    CHECK(!ProgressParser::ParseProgressLine("__MD_PROGRESS__bad|fields").has_value());
    const auto file = ProgressParser::ParseFileLine("__MD_FILE__C:\\视频目录\\movie.mp4");
    CHECK(file.has_value());
    CHECK(*file == "C:\\视频目录\\movie.mp4");

    ProgressParser parser;
    std::vector<std::string> lines;
    auto collect = [&](const std::string& line) { lines.push_back(line); };
    parser.Consume("first\r\n__MD_PROG", collect);
    parser.Consume("RESS__downloading|1|2|2|3|4\rthird\nfour", collect);
    parser.Consume("th", collect);
    parser.Flush(collect);
    CHECK(lines.size() == 4);
    CHECK(lines[0] == "first");
    CHECK(lines[1] == "__MD_PROGRESS__downloading|1|2|2|3|4");
    CHECK(lines[2] == "third");
    CHECK(lines[3] == "fourth");

    ProgressParser splitCrAtBoundary;
    lines.clear();
    splitCrAtBoundary.Consume("one\r", collect);
    splitCrAtBoundary.Consume("\ntwo", collect);
    splitCrAtBoundary.Flush(collect);
    CHECK(lines.size() == 2);
    CHECK(lines[0] == "one");
    CHECK(lines[1] == "two");
}

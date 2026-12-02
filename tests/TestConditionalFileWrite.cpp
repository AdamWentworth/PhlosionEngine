#include "engine/core/ConditionalFileWrite.h"

#include <array>
#include <barrier>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

using namespace engine::files;

void check(bool passed, const char* message) {
    if (!passed) {
        throw std::runtime_error(message);
    }
}

std::string read(std::filesystem::path path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "could not read the saved document");
    return {std::istreambuf_iterator<char>(stream), {}};
}

void checkFileWrites(const std::filesystem::path& root) {
    const auto path = root / "scene.json";
    constexpr std::string_view initial = "original scene\r\n";
    check(writeTextFileIfUnchanged(path, std::nullopt, initial) == ConditionalWriteResult::Saved,
          "could not save a new document");
    check(writeTextFileIfUnchanged(path, "original scene\n", "replacement") == ConditionalWriteResult::Changed &&
          read(path) == initial, "a stale writer replaced a document with different bytes");
    check(writeTextFileIfUnchanged(path, initial, "") == ConditionalWriteResult::Saved && read(path).empty(),
          "an empty document could not be saved");
    check(writeTextFileIfUnchanged(path, std::nullopt, "replacement") == ConditionalWriteResult::Changed,
          "an existing empty document was treated as absent");

    const std::array payloads{std::string(256 * 1024, 'A'), std::string(256 * 1024, 'B')};
    std::array<ConditionalWriteResult, 2> results{};
    std::barrier start(2);
    const auto write = [&](std::size_t index) {
        start.arrive_and_wait();
        results[index] = writeTextFileIfUnchanged(path, "", payloads[index]);
    };
    std::jthread first(write, 0);
    std::jthread second(write, 1);
    first.join();
    second.join();
    const auto winner = results[0] == ConditionalWriteResult::Saved ? 0u : 1u;
    const auto other = results[1u - winner];
    check(results[winner] == ConditionalWriteResult::Saved &&
          (other == ConditionalWriteResult::Changed || other == ConditionalWriteResult::Busy) &&
          read(path) == payloads[winner], "two writers with one saved version did not serialize");
    check(writeTextFileIfUnchanged(path, payloads[winner], "later saved scene") == ConditionalWriteResult::Saved &&
          read(path) == "later saved scene", "the previous writer retained the document lock");
}

} // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected a test output directory");
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        checkFileWrites(std::filesystem::path(argv[1]) / std::to_string(stamp));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

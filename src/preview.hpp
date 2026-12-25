#pragma once
#include <string>

int run_preview(const std::string &file, bool light, bool verbose, const std::string &output,
                const std::string &baseline, bool snapshot_only, bool empty_items);

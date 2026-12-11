// The classic Mac's file helpers that Verity's code has no name for (MacFiles.cpp).
#pragma once

#include <string>
#include <vector>

namespace verity::classic {

// The files (not folders) in `folder`, a path relative to the data folder, each as "folder/name".
std::vector<std::string> FilesInFolder(const std::string& folder);

// Makes `folder`, beside the application, the default directory every relative path starts from (the original ran
// beside its data). False when there is no such folder.
bool EnterDataFolder(const std::string& folder);

} // namespace verity::classic

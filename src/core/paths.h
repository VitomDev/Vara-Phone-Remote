#pragma once

#include <filesystem>

namespace vara {

std::filesystem::path ExecutablePath();

// %LOCALAPPDATA%\Vara Phone Remote, where the certificate is kept. The
// uninstaller removes it.
std::filesystem::path DataDirectory();

}  // namespace vara

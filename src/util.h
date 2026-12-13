#pragma once
#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using Bytes = std::vector<std::uint8_t>;

std::wstring widen(const std::string& text);
std::string narrow(const std::wstring& text);
std::filesystem::path appFolder();
std::filesystem::path dataFolder();
std::filesystem::path logFolder();
bool isDev();
void logLine(const std::string& message);
void setLogName(const wchar_t* name);
Bytes readFile(const std::filesystem::path& path);
bool writeFile(const std::filesystem::path& path, const Bytes& data);
std::string base64UrlEncode(const std::string& text);
std::string base64Encode(const Bytes& data);
std::string urlEncode(const std::string& text);
double nowSeconds();

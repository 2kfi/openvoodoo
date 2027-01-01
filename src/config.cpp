#include "ov/config.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <vector>

namespace ov {
namespace {

std::string trim(const std::string &s) {
  size_t begin = 0;
  size_t end = s.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(s[begin])))
    ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1])))
    --end;
  return s.substr(begin, end - begin);
}

std::string lower(std::string s) {
  for (char &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

} // namespace

Config::Config() = default;

Config::Config(const std::string &path) { load(path); }

bool Config::load(const std::string &path) {
  std::ifstream file(path);
  if (!file)
    return false;
  values_.clear();
  std::string section;
  std::string line;
  while (std::getline(file, line)) {
    line = trim(line);
    if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '/')
      continue;
    if (line.front() == '[' && line.back() == ']') {
      section = trim(line.substr(1, line.size() - 2));
      continue;
    }
    const size_t equals = line.find('=');
    if (equals == std::string::npos)
      continue;
    const std::string key = trim(line.substr(0, equals));
    const std::string value = trim(line.substr(equals + 1));
    if (key.empty())
      continue;
    values_[lower(section.empty() ? key : section + "." + key)] = value;
  }
  return true;
}

bool Config::save(const std::string &path) const {
  std::ofstream file(path);
  if (!file)
    return false;
  std::vector<std::string> keys;
  keys.reserve(values_.size());
  for (const auto &entry : values_)
    keys.push_back(entry.first);
  std::sort(keys.begin(), keys.end());
  std::string section;
  for (const auto &key : keys) {
    const size_t dot = key.find('.');
    const std::string current = dot == std::string::npos ? "" : key.substr(0, dot);
    if (current != section) {
      if (!section.empty())
        file << '\n';
      section = current;
      if (!section.empty())
        file << '[' << section << "]\n";
    }
    file << (dot == std::string::npos ? key : key.substr(dot + 1)) << '=' << values_.at(key)
         << '\n';
  }
  return static_cast<bool>(file);
}

bool Config::has(const std::string &key) const {
  return values_.find(lower(key)) != values_.end();
}

int Config::getInt(const std::string &key, int fallback) const {
  const auto it = values_.find(lower(key));
  if (it == values_.end())
    return fallback;
  try {
    return std::stoi(it->second);
  } catch (...) {
    return fallback;
  }
}

bool Config::getBool(const std::string &key, bool fallback) const {
  const auto it = values_.find(lower(key));
  if (it == values_.end())
    return fallback;
  const std::string value = lower(it->second);
  if (value == "true" || value == "on" || value == "yes" || value == "1")
    return true;
  if (value == "false" || value == "off" || value == "no" || value == "0")
    return false;
  return fallback;
}

std::string Config::getString(const std::string &key, const std::string &fallback) const {
  const auto it = values_.find(lower(key));
  return it == values_.end() ? fallback : it->second;
}

void Config::set(const std::string &key, int value) { values_[lower(key)] = std::to_string(value); }

void Config::set(const std::string &key, bool value) { values_[lower(key)] = value ? "true" : "false"; }

void Config::set(const std::string &key, const std::string &value) { values_[lower(key)] = value; }

void Config::clear() { values_.clear(); }

} // namespace ov

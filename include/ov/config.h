#pragma once

#include <string>
#include <unordered_map>

namespace ov {

class Config {
public:
  Config();
  explicit Config(const std::string &path);

  bool load(const std::string &path);
  bool save(const std::string &path) const;
  void clear();
  bool has(const std::string &key) const;

  int getInt(const std::string &key, int fallback) const;
  bool getBool(const std::string &key, bool fallback) const;
  std::string getString(const std::string &key, const std::string &fallback) const;

  void set(const std::string &key, int value);
  void set(const std::string &key, bool value);
  void set(const std::string &key, const std::string &value);

  const std::unordered_map<std::string, std::string> &values() const { return values_; }

private:
  std::unordered_map<std::string, std::string> values_;
};

} // namespace ov

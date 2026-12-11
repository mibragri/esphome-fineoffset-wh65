// Host-test stand-in: log lines are collected for assertions.
#pragma once
#include <cstdio>
#include <string>
#include <vector>
namespace esphome {
extern std::vector<std::string> g_log;
}
#define ESP_LOG_(lvl, tag, ...) \
  do { \
    char b_[256]; \
    std::snprintf(b_, sizeof b_, __VA_ARGS__); \
    esphome::g_log.push_back(std::string(lvl) + " " + b_); \
  } while (0)
#define ESP_LOGW(tag, ...) ESP_LOG_("W", tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) ESP_LOG_("I", tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) ESP_LOG_("D", tag, __VA_ARGS__)
#define ESP_LOGV(tag, ...) ESP_LOG_("V", tag, __VA_ARGS__)
#define ESP_LOGCONFIG(tag, ...) ESP_LOG_("C", tag, __VA_ARGS__)

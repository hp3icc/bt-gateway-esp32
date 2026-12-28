#pragma once
#include <stdio.h>
void test_log(char level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define ESP_LOGI(tag, ...) ((void)(tag), test_log('I', __VA_ARGS__))
#define ESP_LOGW(tag, ...) ((void)(tag), test_log('W', __VA_ARGS__))
#define ESP_LOGE(tag, ...) ((void)(tag), test_log('E', __VA_ARGS__))

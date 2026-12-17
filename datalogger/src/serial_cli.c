#include "serial_cli.h"
#include "config.h"

#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *TAG = "serial_cli";
#define LINE_SIZE 512

static void print_reply(const char *reply)
{
    printf("%s\n", reply);
    fflush(stdout);
}

static void apply_json_line(const char *line)
{
    char reply[2048];
    config_apply_command(line, reply, sizeof(reply));
    if (reply[0]) print_reply(reply);
}

static void apply_root(cJSON *root)
{
    if (!root) {
        apply_json_line("{}");
        return;
    }
    char *line = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!line) return;
    apply_json_line(line);
    cJSON_free(line);
}

static void print_help(void)
{
    printf(
        "Datalogger serial config commands:\n"
        "  help\n"
        "  status\n"
        "  set <scan_seconds> <send_seconds>\n"
        "  wifi <ssid> <password|-> <host> [port] [path]\n"
        "  wifi on | wifi off\n"
        "  target <host> [port] [path]\n"
        "  pause | resume | scan | send | reset\n"
        "JSON command lines are also accepted, e.g.\n"
        "  {\"cmd\":\"wifi\",\"ssid\":\"MyAP\",\"pass\":\"secret\",\"host\":\"192.168.1.50\",\"port\":8080}\n");
    fflush(stdout);
}

static bool parse_seconds(const char *s, uint32_t *ms_out)
{
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 10);
    if (!end || *end != '\0' || v == 0) return false;
    *ms_out = (uint32_t)(v * 1000UL);
    return true;
}

static void process_line(char *line)
{
    char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return;
    if (*p == '{') {
        apply_json_line(p);
        return;
    }

    char *argv[8];
    int argc = 0;
    char *save = NULL;
    for (char *tok = strtok_r(p, " \t", &save);
         tok && argc < (int)(sizeof(argv) / sizeof(argv[0]));
         tok = strtok_r(NULL, " \t", &save)) {
        argv[argc++] = tok;
    }
    if (argc == 0) return;

    if (strcmp(argv[0], "help") == 0) {
        print_help();
    } else if (strcmp(argv[0], "status") == 0) {
        apply_json_line("{\"cmd\":\"status\"}");
    } else if (strcmp(argv[0], "set") == 0) {
        if (argc < 3) {
            printf("usage: set <scan_seconds> <send_seconds>\n");
            return;
        }
        uint32_t scan_s = 0, send_s = 0;
        if (!parse_seconds(argv[1], &scan_s) ||
            !parse_seconds(argv[2], &send_s)) {
            printf("invalid seconds\n");
            return;
        }
        cJSON *root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "cmd", "set");
        cJSON_AddNumberToObject(root, "scan_ms", scan_s);
        cJSON_AddNumberToObject(root, "send_ms", send_s);
        apply_root(root);
    } else if (strcmp(argv[0], "wifi") == 0) {
        if (argc >= 2 && strcmp(argv[1], "off") == 0) {
            apply_json_line("{\"cmd\":\"wifi\",\"enable\":false}");
        } else if (argc >= 2 && strcmp(argv[1], "on") == 0) {
            apply_json_line("{\"cmd\":\"wifi\",\"enable\":true}");
        } else if (argc >= 4) {
            cJSON *root = cJSON_CreateObject();
            cJSON_AddStringToObject(root, "cmd", "wifi");
            cJSON_AddStringToObject(root, "ssid", argv[1]);
            cJSON_AddStringToObject(root, "pass",
                                    strcmp(argv[2], "-") == 0 ? "" : argv[2]);
            cJSON_AddStringToObject(root, "host", argv[3]);
            if (argc >= 5) cJSON_AddNumberToObject(root, "port", atoi(argv[4]));
            if (argc >= 6) cJSON_AddStringToObject(root, "path", argv[5]);
            apply_root(root);
        } else {
            printf("usage: wifi <ssid> <password|-> <host> [port] [path]\n");
        }
    } else if (strcmp(argv[0], "target") == 0) {
        if (argc < 2) {
            printf("usage: target <host> [port] [path]\n");
            return;
        }
        cJSON *root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "cmd", "wifi");
        cJSON_AddStringToObject(root, "host", argv[1]);
        if (argc >= 3) cJSON_AddNumberToObject(root, "port", atoi(argv[2]));
        if (argc >= 4) cJSON_AddStringToObject(root, "path", argv[3]);
        apply_root(root);
    } else if (strcmp(argv[0], "pause") == 0) {
        apply_json_line("{\"cmd\":\"pause\",\"paused\":true}");
    } else if (strcmp(argv[0], "resume") == 0) {
        apply_json_line("{\"cmd\":\"pause\",\"paused\":false}");
    } else if (strcmp(argv[0], "scan") == 0) {
        apply_json_line("{\"cmd\":\"scan\"}");
    } else if (strcmp(argv[0], "send") == 0) {
        apply_json_line("{\"cmd\":\"send\"}");
    } else if (strcmp(argv[0], "reset") == 0) {
        apply_json_line("{\"cmd\":\"reset\"}");
    } else {
        printf("unknown command '%s' (type help)\n", argv[0]);
        fflush(stdout);
    }
}

static void serial_cli_task(void *arg)
{
    (void)arg;
    char line[LINE_SIZE];
    size_t len = 0;
    ESP_LOGI(TAG, "serial config ready on console stdin/stdout (type: help)");

    for (;;) {
        uint8_t ch;
        int n = (int)read(STDIN_FILENO, &ch, 1);
        if (n <= 0) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (len > 0) {
                line[len] = '\0';
                process_line(line);
                len = 0;
            }
        } else if (ch == 0x7f || ch == '\b') {
            if (len > 0) len--;
        } else if (ch >= 0x20 && len < sizeof(line) - 1) {
            line[len++] = (char)ch;
        }
    }
}

void serial_cli_init(void)
{
    xTaskCreate(serial_cli_task, "serial_cli", 6144, NULL, 4, NULL);
}

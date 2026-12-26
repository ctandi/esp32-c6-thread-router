// SPDX-License-Identifier: MPL-2.0
#include "captive_dns.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static void dns_task(void *arg)
{
    static uint8_t query[512], answer[544];
    const uint8_t ip[4] = {192, 168, 4, 1};
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in me = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (sock < 0 || bind(sock, (struct sockaddr *)&me, sizeof(me)) != 0) {
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        int n = recvfrom(sock, query, sizeof(query), 0, (struct sockaddr *)&from, &from_len);
        if (n <= 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        size_t len = captive_dns_answer(query, (size_t)n, ip, answer, sizeof(answer));
        if (len) {
            sendto(sock, answer, len, 0, (struct sockaddr *)&from, from_len);
        }
    }
}

void captive_dns_start(void)
{
    xTaskCreate(dns_task, "captive_dns", 3072, NULL, 3, NULL);
}

#ifndef THREAD_UTILS_H
#define THREAD_UTILS_H

#include <sys/resource.h>
#include <sched.h>
#include <pthread.h>
#include <thread>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

inline bool parse_cpu_list_string(const std::string &str, cpu_set_t &cpuset) {
    CPU_ZERO(&cpuset);
    std::stringstream ss(str);
    std::string token;
    int count = 0;
    while (std::getline(ss, token, ',')) {
        size_t dash = token.find('-');
        if (dash != std::string::npos) {
            int start = std::stoi(token.substr(0, dash));
            int end = std::stoi(token.substr(dash + 1));
            for (int c = start; c <= end && c < CPU_SETSIZE; ++c) {
                if (c >= 0) {
                    CPU_SET(c, &cpuset);
                    ++count;
                }
            }
        } else if (!token.empty()) {
            int c = std::stoi(token);
            if (c >= 0 && c < CPU_SETSIZE) {
                CPU_SET(c, &cpuset);
                ++count;
            }
        }
    }
    return count > 0;
}

inline cpu_set_t detect_secondary_ccx_mask() {
    cpu_set_t mask;
    CPU_ZERO(&mask);
    unsigned int n = std::thread::hardware_concurrency();
    if (n < 4) {
        for (unsigned int i = 0; i < n; ++i) {
            CPU_SET(i, &mask);
        }
        return mask;
    }

    std::ifstream f0("/sys/devices/system/cpu/cpu0/cache/index3/shared_cpu_list");
    std::string l3_0;
    if (f0 && std::getline(f0, l3_0)) {
        cpu_set_t ccx0;
        if (parse_cpu_list_string(l3_0, ccx0)) {
            int secondary_count = 0;
            for (unsigned int i = 0; i < n && i < CPU_SETSIZE; ++i) {
                if (!CPU_ISSET(i, &ccx0)) {
                    CPU_SET(i, &mask);
                    ++secondary_count;
                }
            }
            if (secondary_count >= 2) {
                return mask;
            }
        }
    }

    CPU_ZERO(&mask);
    for (unsigned int i = n / 2; i < n && i < CPU_SETSIZE; ++i) {
        CPU_SET(i, &mask);
    }
    return mask;
}

inline void set_background_thread_affinity_and_priority() {
    setpriority(PRIO_PROCESS, 0, 10);
    unsigned int n = std::thread::hardware_concurrency();
    if (n >= 4) {
        cpu_set_t cpuset = detect_secondary_ccx_mask();
        pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
    }
}

#endif

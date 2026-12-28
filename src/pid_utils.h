#ifndef PID_UTILS_H
#define PID_UTILS_H

#include <string>
#include <fstream>
#include <cstdio>
#include <unistd.h>
#include <signal.h>
#include <sys/file.h>
#include <fcntl.h>

inline std::string get_recorder_pid_file_path() {
    return "/tmp/screen-recorder-" + std::to_string(getuid()) + ".pid";
}

inline std::string get_recorder_lock_file_path() {
    return "/tmp/screen-recorder-" + std::to_string(getuid()) + ".lock";
}

inline bool is_recorder_process_alive(pid_t pid) {
    if (pid <= 0 || kill(pid, 0) != 0) {
        return false;
    }
    std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
    if (!comm) {
        return false;
    }
    std::string name;
    if (!std::getline(comm, name)) {
        return false;
    }
    return name.rfind("screen-recorder", 0) == 0;
}

inline void write_recorder_pid_file(pid_t pid) {
    std::string path = get_recorder_pid_file_path();
    FILE *pf = fopen(path.c_str(), "w");
    if (pf) {
        fprintf(pf, "%d\n", pid);
        fclose(pf);
    }
}

inline void remove_recorder_pid_file_if_owned(pid_t self_pid) {
    std::string path = get_recorder_pid_file_path();
    FILE *pf = fopen(path.c_str(), "r");
    if (pf) {
        pid_t pid = 0;
        bool matches = (fscanf(pf, "%d", &pid) == 1 && pid == self_pid);
        fclose(pf);
        if (matches) {
            unlink(path.c_str());
        }
    }
}

#endif

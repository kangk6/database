// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "storage/disk_manager.h"

#include <assert.h>    // for assert
#include <sys/stat.h>  // for stat
#include <unistd.h>    // for lseek
#include <fcntl.h>     // for open

#include <algorithm>
#include <filesystem>
#include <limits>
#include <system_error>

#include "common/defs.h"
#include "common/errors.h"

namespace fs = std::filesystem;

namespace {

/**
 * @brief 查找与指定路径指向同一底层物理文件的已打开文件描述符。
 *
 * 优先按路径字符串在 path2fd 中快速查找；若未直接命中（如 "a.bin"、"./a.bin" 或绝对路径等别名），
 * 则通过 stat 与 fstat 获取元数据，并同时比对设备号 st_dev 与索引节点号 st_ino 判断是否为同一文件，
 * 从而在不修改 fd2path 原始路径映射的前提下识别已打开文件。
 *
 * @param path2fd 路径到文件描述符的映射表。
 * @param fd2path 文件描述符到原始路径的映射表。
 * @param path 待检查的文件路径。
 * @return 若对应底层文件已打开则返回其文件描述符，否则返回 -1。
 */
int find_open_fd(const std::unordered_map<std::string, int>& path2fd,
                 const std::unordered_map<int, std::string>& fd2path,
                 const std::string& path) {
    // 快速路径：路径字符串完全一致时直接命中
    if (auto it = path2fd.find(path); it != path2fd.end()) {
        return it->second;
    }
    struct stat target_st {};
    if (stat(path.c_str(), &target_st) != 0) {
        return -1;
    }
    // 遍历已打开的文件描述符，通过 (st_dev, st_ino) 识别路径别名指向的同一物理文件
    for (const auto& [open_fd, _] : fd2path) {
        struct stat open_st {};
        if (fstat(open_fd, &open_st) == 0 && open_st.st_dev == target_st.st_dev &&
            open_st.st_ino == target_st.st_ino) {
            return open_fd;
        }
    }
    return -1;
}

}  // namespace

DiskManager::DiskManager() = default;

/**
 * @brief 将内存缓冲区中的数据写入指定文件的目标页面。
 * @param fd 已打开磁盘文件的文件描述符。
 * @param page_no 目标页面编号（从 0 开始）。
 * @param offset 待写入数据的内存首地址。
 * @param num_bytes 写入字节数，通常为 PAGE_SIZE，也可小于完整页面大小（如仅写文件头）。
 * @throws UnixError lseek 定位页面偏移失败。
 * @throws InternalError 实际写入字节数与 num_bytes 不一致。
 */
void DiskManager::write_page(int fd, page_id_t page_no, const char* offset, int num_bytes) {
    // 使用 off_t 计算文件偏移量，避免大文件场景下 page_no * PAGE_SIZE 发生 32 位整型溢出
    off_t file_offset = static_cast<off_t>(page_no) * PAGE_SIZE;
    if (lseek(fd, file_offset, SEEK_SET) == -1) {
        throw UnixError();
    }
    ssize_t bytes_written = write(fd, offset, num_bytes);
    if (bytes_written != num_bytes) {
        throw InternalError("DiskManager::write_page Error");
    }
}

/**
 * @brief 从指定文件的目标页面读取数据到内存缓冲区。
 * @param fd 已打开磁盘文件的文件描述符。
 * @param page_no 目标页面编号（从 0 开始）。
 * @param offset 接收读取数据的内存首地址。
 * @param num_bytes 读取字节数，通常为 PAGE_SIZE，也可小于完整页面大小（如仅读文件头）。
 * @throws UnixError lseek 定位页面偏移失败。
 * @throws InternalError 实际读取字节数与 num_bytes 不一致。
 */
void DiskManager::read_page(int fd, page_id_t page_no, char* offset, int num_bytes) {
    // 使用 off_t 计算文件偏移量，避免大文件场景下整型溢出
    off_t file_offset = static_cast<off_t>(page_no) * PAGE_SIZE;
    if (lseek(fd, file_offset, SEEK_SET) == -1) {
        throw UnixError();
    }
    ssize_t bytes_read = read(fd, offset, num_bytes);
    if (bytes_read != num_bytes) {
        throw InternalError("DiskManager::read_page Error");
    }
}

/**
 * @brief 为指定文件分配一个新的页面编号。
 * @param fd 目标文件的文件描述符。
 * @return 新分配的页面编号（采用自增策略，返回自增前的当前编号）。
 */
page_id_t DiskManager::allocate_page(int fd) {
    assert(fd >= 0 && fd < MAX_FD);
    return fd2pageno_[fd]++;
}

void DiskManager::deallocate_page(__attribute__((unused)) page_id_t page_id) {}

bool DiskManager::is_dir(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

void DiskManager::create_dir(const std::string& path) {
    std::error_code error;
    if (fs::create_directory(path, error)) {
        return;
    }
    if (error) {
        throw InternalError("cannot create directory " + path + ": " + error.message());
    }
    throw FileExistsError(path);
}

void DiskManager::destroy_dir(const std::string& path) {
    std::error_code error;
    const auto removed = fs::remove_all(path, error);
    if (error) {
        throw InternalError("cannot remove directory " + path + ": " + error.message());
    }
    if (removed == 0) {
        throw FileNotFoundError(path);
    }
}

/**
 * @brief 判断指定路径是否为已存在的常规文件。
 * @param path 待检查的文件路径。
 * @return 若路径存在且为常规文件返回 true，否则返回 false。
 */
bool DiskManager::is_file(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

/**
 * @brief 创建指定路径的磁盘文件，创建后立即关闭描述符而不登记到打开列表。
 * @param path 待创建的文件路径。
 * @throws FileExistsError 目标文件已存在。
 * @throws UnixError 底层 open 或 close 系统调用失败。
 */
void DiskManager::create_file(const std::string& path) {
    if (is_file(path)) {
        throw FileExistsError(path);
    }
    int fd = open(path.c_str(), O_CREAT | O_RDWR, 0644);
    if (fd == -1) {
        throw UnixError();
    }
    // 创建完成后立即释放文件描述符，后续打开由 open_file 统一登记管理
    if (close(fd) == -1) {
        throw UnixError();
    }
}

/**
 * @brief 删除指定路径的磁盘文件。
 * @param path 待删除的文件路径。
 * @throws FileNotFoundError 目标文件不存在。
 * @throws FileNotClosedError 目标文件仍处于打开状态（含路径别名指向同一底层文件的情形）。
 * @throws UnixError 底层 unlink 系统调用失败。
 */
void DiskManager::destroy_file(const std::string& path) {
    if (!is_file(path)) {
        throw FileNotFoundError(path);
    }
    // 防止删除尚未关闭的文件，借助 find_open_fd 兼容不同路径写法
    if (find_open_fd(path2fd_, fd2path_, path) != -1) {
        throw FileNotClosedError(path);
    }
    if (unlink(path.c_str()) == -1) {
        throw UnixError();
    }
}

/**
 * @brief 以读写模式打开指定文件，并维护路径与描述符之间的双向映射。
 * @param path 待打开的文件路径。
 * @return 打开后的文件描述符；若底层文件已打开，则直接复用并返回已有描述符。
 * @throws FileNotFoundError 目标文件不存在。
 * @throws UnixError 底层 open 系统调用失败。
 */
int DiskManager::open_file(const std::string& path) {
    if (!is_file(path)) {
        throw FileNotFoundError(path);
    }
    // 若对应底层文件已处于打开状态，直接复用已有 fd，避免重复打开
    if (int open_fd = find_open_fd(path2fd_, fd2path_, path); open_fd != -1) {
        return open_fd;
    }
    int fd = open(path.c_str(), O_RDWR);
    if (fd == -1) {
        throw UnixError();
    }
    // 同步维护双向映射表，便于按路径或按 fd 检索
    path2fd_[path] = fd;
    fd2path_[fd] = path;
    return fd;
}

/**
 * @brief 关闭指定文件描述符，并从双向打开列表中移除对应记录。
 * @param fd 已打开文件的文件描述符。
 * @throws FileNotOpenError 指定描述符不在当前打开列表中。
 * @throws UnixError 底层 close 系统调用失败。
 */
void DiskManager::close_file(int fd) {
    if (!fd2path_.contains(fd)) {
        throw FileNotOpenError(fd);
    }
    if (close(fd) == -1) {
        throw UnixError();
    }
    // 先取出登记时的原始路径，再同步清理 path2fd_ 和 fd2path_
    std::string path = fd2path_[fd];
    path2fd_.erase(path);
    fd2path_.erase(fd);
}

/**
 * @description: 获得文件的大小
 * @return {int} 文件的大小
 * @param {string} &file_name 文件名
 */
int DiskManager::get_file_size(const std::string& file_name) {
    struct stat stat_buf;
    int rc = stat(file_name.c_str(), &stat_buf);
    if (rc != 0) {
        return -1;
    }
    if (stat_buf.st_size < 0 || stat_buf.st_size > std::numeric_limits<int>::max()) {
        throw InternalError("file is too large for the teaching storage manager: " + file_name);
    }
    return static_cast<int>(stat_buf.st_size);
}

int64_t DiskManager::get_file_size(int fd) {
    struct stat stat_buf;
    int rc = fstat(fd, &stat_buf);
    return rc == 0 ? stat_buf.st_size : -1;
}

/**
 * @description: 根据文件句柄获得文件名
 * @return {string} 文件句柄对应文件的文件名
 * @param {int} fd 文件句柄
 */
std::string DiskManager::get_file_name(int fd) {
    // C++20：unordered_map::contains 判断键是否存在，等价于 count(fd)!=0 / find!=end。
    if (!fd2path_.contains(fd)) {
        throw FileNotOpenError(fd);
    }
    return fd2path_[fd];
}

/**
 * @description:  获得文件名对应的文件句柄
 * @return {int} 文件句柄
 * @param {string} &file_name 文件名
 */
int DiskManager::get_file_fd(const std::string& file_name) {
    if (!path2fd_.contains(file_name)) {
        return open_file(file_name);
    }
    return path2fd_[file_name];
}

/**
 * @description:  读取日志文件内容
 * @return {int} 返回读取的数据量，若为-1说明读取数据的起始位置超过了文件大小
 * @param {char} *log_data 读取内容到log_data中
 * @param {int} size 读取的数据量大小
 * @param {int} offset 读取的内容在文件中的位置
 */
int DiskManager::read_log(char* log_data, int size, int offset) {
    // read log file from the previous end
    if (log_fd_ == -1) {
        log_fd_ = open_file(LOG_FILE_NAME);
    }
    if (log_fd_ < 0) {
        throw FileNotOpenError(log_fd_);
    }
    int file_size = get_file_size(LOG_FILE_NAME);
    if (offset > file_size) {
        return -1;
    }

    size = std::min(size, file_size - offset);
    if (size == 0) return 0;
    if (lseek(log_fd_, offset, SEEK_SET) < 0) {
        throw UnixError();
    }
    ssize_t bytes_read = read(log_fd_, log_data, size);
    if (bytes_read < 0) {
        throw UnixError();
    }
    if (bytes_read != size) {
        throw InternalError("short read from database log");
    }
    return static_cast<int>(bytes_read);
}

/**
 * @description: 写日志内容
 * @param {char} *log_data 要写入的日志内容
 * @param {int} size 要写入的内容大小
 */
void DiskManager::write_log(char* log_data, int size) {
    if (log_fd_ == -1) {
        log_fd_ = open_file(LOG_FILE_NAME);
    }
    if (log_fd_ < 0) {
        throw FileNotOpenError(log_fd_);
    }

    // write from the file_end
    if (lseek(log_fd_, 0, SEEK_END) < 0) {
        throw UnixError();
    }
    ssize_t bytes_write = write(log_fd_, log_data, size);
    if (bytes_write != size) {
        throw UnixError();
    }
}

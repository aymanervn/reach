#ifndef REACH_ADAPTERS_WINDOWS_DEPLOY_INTERNAL_H
#define REACH_ADAPTERS_WINDOWS_DEPLOY_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

typedef void (*reach_deploy_process_visit)(DWORD process_id, const wchar_t *image_name,
                                           const wchar_t *exe_path, void *user);

void reach_deploy_visit_session_processes(const wchar_t *image_name,
                                          reach_deploy_process_visit visit, void *user);

void reach_deploy_terminate_image(const wchar_t *image_name, DWORD exit_code);

int32_t reach_deploy_remove_tree_checked(const wchar_t *path);

int32_t reach_deploy_file_sha256_hex(const wchar_t *path, char out_hex[65]);

int32_t reach_deploy_copy_tree(const wchar_t *source_dir, const wchar_t *dest_dir);

int32_t reach_deploy_directory_size_bytes(const wchar_t *dir, uint64_t *out_bytes);

int32_t reach_deploy_free_space_bytes(const wchar_t *path, uint64_t *out_bytes);

void reach_deploy_join(wchar_t *out, size_t capacity, const wchar_t *left, const wchar_t *right);

int32_t reach_deploy_path_starts_with(const wchar_t *path, const wchar_t *prefix);

#endif
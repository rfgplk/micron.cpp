//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "types.hpp"

// needs to be inline
inline thread_local i32 __micron_errno = 0;

inline i32 *
__micron_errno_location(void)
{
  return &__micron_errno;
}

#ifndef errno
#define errno (*__micron_errno_location())
#endif

namespace micron
{

template<int Val>
inline __attribute__((always_inline)) void
set_errno(void)
{
  errno = Val;
}

inline __attribute__((always_inline)) void
set_errno(i32 val)
{
  errno = val;
}

template<typename T>
  requires(micron::is_arithmetic_v<T> and micron::is_convertible_v<T, i32>)
inline __attribute__((always_inline)) void
set_errno(const T val)
{
  errno = static_cast<i32>(val);
}

namespace error
{

inline constexpr i32 permissions = 1;
inline constexpr i32 no_entry = 2;
inline constexpr i32 no_process = 3;
inline constexpr i32 interrupted = 4;
inline constexpr i32 io_error = 5;
inline constexpr i32 no_such_device = 6;
inline constexpr i32 arguments_too_big = 7;
inline constexpr i32 exec_error = 8;
inline constexpr i32 bad_file_number = 9;
inline constexpr i32 no_child_process = 10;
inline constexpr i32 deadlock = 11;
inline constexpr i32 out_of_memory = 12;
inline constexpr i32 permission_denied = 13;
inline constexpr i32 bad_address = 14;
inline constexpr i32 block_device_req = 15;
inline constexpr i32 device_busy = 16;
inline constexpr i32 file_exists = 17;
inline constexpr i32 cross_device_link = 18;
inline constexpr i32 no_device = 19;
inline constexpr i32 not_a_dir = 20;
inline constexpr i32 is_a_dir = 21;
inline constexpr i32 invalid_arg = 22;
inline constexpr i32 file_table_ovflw = 23;
inline constexpr i32 too_many_files = 24;
inline constexpr i32 not_a_tty = 25;
inline constexpr i32 text_busy = 26;
inline constexpr i32 file_too_big = 27;
inline constexpr i32 no_space = 28;
inline constexpr i32 illegal_seek = 29;
inline constexpr i32 read_only_fs = 30;
inline constexpr i32 too_many_links = 31;
inline constexpr i32 broken_pipe = 32;
inline constexpr i32 out_of_domain = 33;
inline constexpr i32 not_representable = 34;
inline constexpr i32 try_again = 35;
inline constexpr i32 in_progress = 36;
inline constexpr i32 already_in_progress = 37;
inline constexpr i32 not_a_socket = 38;
inline constexpr i32 dest_addr_required = 39;
inline constexpr i32 message_too_long = 40;
inline constexpr i32 wrong_protocol = 41;
inline constexpr i32 proto_not_available = 42;
inline constexpr i32 proto_not_supported = 43;
inline constexpr i32 socket_not_supported = 44;
inline constexpr i32 op_not_supported = 45;
inline constexpr i32 proto_family_not_supported = 46;
inline constexpr i32 addr_family_not_supported = 47;
inline constexpr i32 addr_in_use = 48;
inline constexpr i32 addr_not_available = 49;
inline constexpr i32 network_down = 50;
inline constexpr i32 network_unreachable = 51;
inline constexpr i32 network_reset = 52;
inline constexpr i32 connection_aborted = 53;
inline constexpr i32 connection_reset = 54;
inline constexpr i32 no_buffer_space = 55;
inline constexpr i32 is_connected = 56;
inline constexpr i32 not_connected = 57;
inline constexpr i32 endpoint_shutdown = 58;
inline constexpr i32 too_many_refs = 59;
inline constexpr i32 timed_out = 60;
inline constexpr i32 connection_refused = 61;
inline constexpr i32 too_many_symlinks = 62;
inline constexpr i32 name_too_long = 63;
inline constexpr i32 host_down = 64;
inline constexpr i32 host_unreachable = 65;
inline constexpr i32 dir_not_empty = 66;
inline constexpr i32 eproclim = 67;
inline constexpr i32 too_many_users = 68;
inline constexpr i32 quota_exceeded = 69;
inline constexpr i32 stale_file_handle = 70;
inline constexpr i32 object_is_remote = 71;
inline constexpr i32 ebadrpc = 72;
inline constexpr i32 erpcmismatch = 73;
inline constexpr i32 eprogunavail = 74;
inline constexpr i32 eprogmismatch = 75;
inline constexpr i32 eprocunavail = 76;
inline constexpr i32 no_record_locks = 77;
inline constexpr i32 bad_syscall = 78;
inline constexpr i32 wrong_file_type = 79;
inline constexpr i32 auth = 80;
inline constexpr i32 need_auth = 81;
inline constexpr i32 identifier_removed = 82;
inline constexpr i32 no_message = 83;
inline constexpr i32 overflow = 84;
inline constexpr i32 illegal_byte_sequence = 85;
inline constexpr i32 not_supported = 86;
inline constexpr i32 operation_canceled = 87;
inline constexpr i32 not_a_data_message = 88;
inline constexpr i32 no_data_available = 89;
inline constexpr i32 no_stream_resources = 90;
inline constexpr i32 not_a_stream = 91;
inline constexpr i32 stream_timeout = 92;
inline constexpr i32 no_attribute = 93;
inline constexpr i32 multihop_attempted = 94;
inline constexpr i32 link_severed = 95;
inline constexpr i32 proto_error = 96;
inline constexpr i32 owner_died = 97;
inline constexpr i32 state_not_recoverable = 98;
inline constexpr i32 would_block = try_again;
inline constexpr i32 busy = device_busy;
inline constexpr i32 bad_fd = bad_file_number;

inline constexpr const char *permissions_msg = "Operation not permitted *";
inline constexpr const char *no_entry_msg = "No such file or directory *";
inline constexpr const char *no_process_msg = "No such process *";
inline constexpr const char *interrupted_msg = "Interrupted system call *";
inline constexpr const char *io_error_msg = "I/O error *";
inline constexpr const char *no_such_device_msg = "No such device or address *";
inline constexpr const char *arguments_too_big_msg = "Argument list too long *";
inline constexpr const char *exec_error_msg = "Exec format error *";
inline constexpr const char *bad_file_number_msg = "Bad file number *";
inline constexpr const char *no_child_process_msg = "No child processes *";
inline constexpr const char *deadlock_msg = "Resource deadlock would occur *";
inline constexpr const char *out_of_memory_msg = "Out of memory *";
inline constexpr const char *permission_denied_msg = "Permission denied *";
inline constexpr const char *bad_address_msg = "Bad address *";
inline constexpr const char *block_device_req_msg = "Block device required *";
inline constexpr const char *device_busy_msg = "Device or resource busy *";
inline constexpr const char *file_exists_msg = "File exists *";
inline constexpr const char *cross_device_link_msg = "Cross-device link *";
inline constexpr const char *no_device_msg = "No such device *";
inline constexpr const char *not_a_dir_msg = "Not a directory *";
inline constexpr const char *is_a_dir_msg = "Is a directory *";
inline constexpr const char *invalid_arg_msg = "Invalid argument *";
inline constexpr const char *file_table_ovflw_msg = "File table overflow *";
inline constexpr const char *too_many_files_msg = "Too many open files *";
inline constexpr const char *not_a_tty_msg = "Not a typewriter *";
inline constexpr const char *text_busy_msg = "Text file busy *";
inline constexpr const char *file_too_big_msg = "File too large *";
inline constexpr const char *no_space_msg = "No space left on device *";
inline constexpr const char *illegal_seek_msg = "Illegal seek *";
inline constexpr const char *read_only_fs_msg = "Read-only file system *";
inline constexpr const char *too_many_links_msg = "Too many links *";
inline constexpr const char *broken_pipe_msg = "Broken pipe *";
inline constexpr const char *out_of_domain_msg = "Math argument out of domain of func *";
inline constexpr const char *not_representable_msg = "Math result not representable *";
inline constexpr const char *try_again_msg = "Try again *";
inline constexpr const char *in_progress_msg = "Operation now in progress *";
inline constexpr const char *already_in_progress_msg = "Operation already in progress *";
inline constexpr const char *not_a_socket_msg = "Socket operation on non-socket *";
inline constexpr const char *dest_addr_required_msg = "Destination address required *";
inline constexpr const char *message_too_long_msg = "Message too long *";
inline constexpr const char *wrong_protocol_msg = "Protocol wrong type for socket *";
inline constexpr const char *proto_not_available_msg = "Protocol not available *";
inline constexpr const char *proto_not_supported_msg = "Protocol not supported *";
inline constexpr const char *socket_not_supported_msg = "Socket type not supported *";
inline constexpr const char *op_not_supported_msg = "Operation not supported on transport endpoint *";
inline constexpr const char *proto_family_not_supported_msg = "Protocol family not supported *";
inline constexpr const char *addr_family_not_supported_msg = "Address family not supported by protocol *";
inline constexpr const char *addr_in_use_msg = "Address already in use *";
inline constexpr const char *addr_not_available_msg = "Cannot assign requested address *";
inline constexpr const char *network_down_msg = "Network is down *";
inline constexpr const char *network_unreachable_msg = "Network is unreachable *";
inline constexpr const char *network_reset_msg = "Network dropped connection because of reset *";
inline constexpr const char *connection_aborted_msg = "Software caused connection abort *";
inline constexpr const char *connection_reset_msg = "Connection reset by peer *";
inline constexpr const char *no_buffer_space_msg = "No buffer space available *";
inline constexpr const char *is_connected_msg = "Transport endpoint is already connected *";
inline constexpr const char *not_connected_msg = "Transport endpoint is not connected *";
inline constexpr const char *endpoint_shutdown_msg = "Cannot send after transport endpoint shutdown *";
inline constexpr const char *too_many_refs_msg = "Too many references: cannot splice *";
inline constexpr const char *timed_out_msg = "Connection timed out *";
inline constexpr const char *connection_refused_msg = "Connection refused *";
inline constexpr const char *too_many_symlinks_msg = "Too many symbolic links encountered *";
inline constexpr const char *name_too_long_msg = "File name too long *";
inline constexpr const char *host_down_msg = "Host is down *";
inline constexpr const char *host_unreachable_msg = "No route to host *";
inline constexpr const char *dir_not_empty_msg = "Directory not empty *";
inline constexpr const char *eproclim_msg = "eproclim";
inline constexpr const char *too_many_users_msg = "Too many users *";
inline constexpr const char *quota_exceeded_msg = "Quota exceeded *";
inline constexpr const char *stale_file_handle_msg = "Stale file handle *";
inline constexpr const char *object_is_remote_msg = "Object is remote *";
inline constexpr const char *ebadrpc_msg = "ebadrpc";
inline constexpr const char *erpcmismatch_msg = "erpcmismatch";
inline constexpr const char *eprogunavail_msg = "eprogunavail";
inline constexpr const char *eprogmismatch_msg = "eprogmismatch";
inline constexpr const char *eprocunavail_msg = "eprocunavail";
inline constexpr const char *no_record_locks_msg = "No record locks available *";
inline constexpr const char *bad_syscall_msg = "Invalid system call number *";
inline constexpr const char *wrong_file_type_msg = "wrong file type";
inline constexpr const char *auth_msg = "auth";
inline constexpr const char *need_auth_msg = "need auth";
inline constexpr const char *identifier_removed_msg = "Identifier removed *";
inline constexpr const char *no_message_msg = "No message of desired type *";
inline constexpr const char *overflow_msg = "Value too large for defined data type *";
inline constexpr const char *illegal_byte_sequence_msg = "Illegal byte sequence";
inline constexpr const char *not_supported_msg = "Not supported";
inline constexpr const char *operation_canceled_msg = "Operation canceled";
inline constexpr const char *not_a_data_message_msg = "Not a data message";
inline constexpr const char *no_data_available_msg = "No data available";
inline constexpr const char *no_stream_resources_msg = "No stream resources";
inline constexpr const char *not_a_stream_msg = "Not a stream";
inline constexpr const char *stream_timeout_msg = "Stream timeout";
inline constexpr const char *no_attribute_msg = "No attribute";
inline constexpr const char *multihop_attempted_msg = "Multihop attempted";
inline constexpr const char *link_severed_msg = "Link severed";
inline constexpr const char *proto_error_msg = "Proto error";
inline constexpr const char *owner_died_msg = "Owner died";
inline constexpr const char *state_not_recoverable_msg = "State not recoverable";
inline constexpr const char *no_msg = "Unknown errno";

inline constexpr const char *
get_errno(int e)
{
  switch ( e ) {
  case permissions: return permissions_msg;
  case no_entry: return no_entry_msg;
  case no_process: return no_process_msg;
  case interrupted: return interrupted_msg;
  case io_error: return io_error_msg;
  case no_such_device: return no_such_device_msg;
  case arguments_too_big: return arguments_too_big_msg;
  case exec_error: return exec_error_msg;
  case bad_file_number: return bad_file_number_msg;
  case no_child_process: return no_child_process_msg;
  case deadlock: return deadlock_msg;
  case out_of_memory: return out_of_memory_msg;
  case permission_denied: return permission_denied_msg;
  case bad_address: return bad_address_msg;
  case block_device_req: return block_device_req_msg;
  case device_busy: return device_busy_msg;
  case file_exists: return file_exists_msg;
  case cross_device_link: return cross_device_link_msg;
  case no_device: return no_device_msg;
  case not_a_dir: return not_a_dir_msg;
  case is_a_dir: return is_a_dir_msg;
  case invalid_arg: return invalid_arg_msg;
  case file_table_ovflw: return file_table_ovflw_msg;
  case too_many_files: return too_many_files_msg;
  case not_a_tty: return not_a_tty_msg;
  case text_busy: return text_busy_msg;
  case file_too_big: return file_too_big_msg;
  case no_space: return no_space_msg;
  case illegal_seek: return illegal_seek_msg;
  case read_only_fs: return read_only_fs_msg;
  case too_many_links: return too_many_links_msg;
  case broken_pipe: return broken_pipe_msg;
  case out_of_domain: return out_of_domain_msg;
  case not_representable: return not_representable_msg;
  case try_again: return try_again_msg;
  case in_progress: return in_progress_msg;
  case already_in_progress: return already_in_progress_msg;
  case not_a_socket: return not_a_socket_msg;
  case dest_addr_required: return dest_addr_required_msg;
  case message_too_long: return message_too_long_msg;
  case wrong_protocol: return wrong_protocol_msg;
  case proto_not_available: return proto_not_available_msg;
  case proto_not_supported: return proto_not_supported_msg;
  case socket_not_supported: return socket_not_supported_msg;
  case op_not_supported: return op_not_supported_msg;
  case proto_family_not_supported: return proto_family_not_supported_msg;
  case addr_family_not_supported: return addr_family_not_supported_msg;
  case addr_in_use: return addr_in_use_msg;
  case addr_not_available: return addr_not_available_msg;
  case network_down: return network_down_msg;
  case network_unreachable: return network_unreachable_msg;
  case network_reset: return network_reset_msg;
  case connection_aborted: return connection_aborted_msg;
  case connection_reset: return connection_reset_msg;
  case no_buffer_space: return no_buffer_space_msg;
  case is_connected: return is_connected_msg;
  case not_connected: return not_connected_msg;
  case endpoint_shutdown: return endpoint_shutdown_msg;
  case too_many_refs: return too_many_refs_msg;
  case timed_out: return timed_out_msg;
  case connection_refused: return connection_refused_msg;
  case too_many_symlinks: return too_many_symlinks_msg;
  case name_too_long: return name_too_long_msg;
  case host_down: return host_down_msg;
  case host_unreachable: return host_unreachable_msg;
  case dir_not_empty: return dir_not_empty_msg;
  case eproclim: return eproclim_msg;
  case too_many_users: return too_many_users_msg;
  case quota_exceeded: return quota_exceeded_msg;
  case stale_file_handle: return stale_file_handle_msg;
  case object_is_remote: return object_is_remote_msg;
  case ebadrpc: return ebadrpc_msg;
  case erpcmismatch: return erpcmismatch_msg;
  case eprogunavail: return eprogunavail_msg;
  case eprogmismatch: return eprogmismatch_msg;
  case eprocunavail: return eprocunavail_msg;
  case no_record_locks: return no_record_locks_msg;
  case bad_syscall: return bad_syscall_msg;
  case wrong_file_type: return wrong_file_type_msg;
  case auth: return auth_msg;
  case need_auth: return need_auth_msg;
  case identifier_removed: return identifier_removed_msg;
  case no_message: return no_message_msg;
  case overflow: return overflow_msg;
  case illegal_byte_sequence: return illegal_byte_sequence_msg;
  case not_supported: return not_supported_msg;
  case operation_canceled: return operation_canceled_msg;
  case not_a_data_message: return not_a_data_message_msg;
  case no_data_available: return no_data_available_msg;
  case no_stream_resources: return no_stream_resources_msg;
  case not_a_stream: return not_a_stream_msg;
  case stream_timeout: return stream_timeout_msg;
  case no_attribute: return no_attribute_msg;
  case multihop_attempted: return multihop_attempted_msg;
  case link_severed: return link_severed_msg;
  case proto_error: return proto_error_msg;
  case owner_died: return owner_died_msg;
  case state_not_recoverable: return state_not_recoverable_msg;
  default: return no_msg;
  }
}

template<int e>
inline constexpr auto
const_get_errno()
{
  return get_errno(e);
}

inline auto
what_errno()
{
  return get_errno(errno);
}
}      // namespace error
}      // namespace micron

#ifndef EPERM
#define EPERM 1
#define ENOENT 2
#define ESRCH 3
#define EINTR 4
#define EIO 5
#define ENXIO 6
#define E2BIG 7
#define ENOEXEC 8
#define EBADF 9
#define ECHILD 10
#define EDEADLK 11
#define ENOMEM 12
#define EACCES 13
#define EFAULT 14
#define ENOTBLK 15
#define EBUSY 16
#define EEXIST 17
#define EXDEV 18
#define ENODEV 19
#define ENOTDIR 20
#define EISDIR 21
#define EINVAL 22
#define ENFILE 23
#define EMFILE 24
#define ENOTTY 25
#define ETXTBSY 26
#define EFBIG 27
#define ENOSPC 28
#define ESPIPE 29
#define EROFS 30
#define EMLINK 31
#define EPIPE 32
#define EDOM 33
#define ERANGE 34
#define EAGAIN 35
#define EINPROGRESS 36
#define EALREADY 37
#define ENOTSOCK 38
#define EDESTADDRREQ 39
#define EMSGSIZE 40
#define EPROTOTYPE 41
#define ENOPROTOOPT 42
#define EPROTONOSUPPORT 43
#define ESOCKTNOSUPPORT 44
#define EOPNOTSUPP 45
#define EPFNOSUPPORT 46
#define EAFNOSUPPORT 47
#define EADDRINUSE 48
#define EADDRNOTAVAIL 49
#define ENETDOWN 50
#define ENETUNREACH 51
#define ENETRESET 52
#define ECONNABORTED 53
#define ECONNRESET 54
#define ENOBUFS 55
#define EISCONN 56
#define ENOTCONN 57
#define ESHUTDOWN 58
#define ETOOMANYREFS 59
#define ETIMEDOUT 60
#define ECONNREFUSED 61
#define ELOOP 62
#define ENAMETOOLONG 63
#define EHOSTDOWN 64
#define EHOSTUNREACH 65
#define ENOTEMPTY 66
#define EPROCLIM 67
#define EUSERS 68
#define EDQUOT 69
#define ESTALE 70
#define EREMOTE 71
#define EBADRPC 72
#define ERPCMISMATCH 73
#define EPROGUNAVAIL 74
#define EPROGMISMATCH 75
#define EPROCUNAVAIL 76
#define ENOLCK 77
#define ENOSYS 78
#define EFTYPE 79
#define EAUTH 80
#define ENEEDAUTH 81
#define EIDRM 82
#define ENOMSG 83
#define EOVERFLOW 84
#define EILSEQ 85
#define ENOTSUP 86
#define ECANCELED 87
#define EBADMSG 88
#define ENODATA 89
#define ENOSR 90
#define ENOSTR 91
#define ETIME 92
#define ENOATTR 93
#define EMULTIHOP 94
#define ENOLINK 95
#define EPROTO 96
#define EOWNERDEAD 97
#define ENOTRECOVERABLE 98
#define EWOULDBLOCK EAGAIN
#endif

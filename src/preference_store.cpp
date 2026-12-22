// SPDX-License-Identifier: MPL-2.0
#include "preference_store.hpp"
#include "workspace.hpp"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(ME_NATIVE_QNX)
#include <stdint.h>
#include <time.h>
#endif

namespace methanol {
namespace preference_store {
namespace {

// The settings this build writes. Builds up to 0.4.0-beta.3 read and write
// only kLegacyName, 0.4.0-beta.4 only kPreviousName (MEW7), and 0.4.0-beta.5
// to beta.7 only kV8Name (MEW8), 0.4.0-beta.8 and beta.9 only kV9Name (MEW9),
// 0.4.0-beta.10 only kV10Name (MEWA), 0.4.0-beta.11 and beta.12 only kV11Name (MEWB), 0.4.0-beta.13 only kV12Name (MEWC),
// 0.4.0-beta.14 to 0.5.0-beta.2 only kV13Name (MEWD), builds between
// those and mid-fill correction only kV14Name (MEWE), and 0.5.0-beta.3 to
// beta.5 only kV15Name (MEWF, whose reader refuses the pump blends' confirmed
// bits this build adds);
// each rejects a newer record and replaces a
// record it can't read with its own on its first save. Writing kName
// instead keeps a rollback from erasing newer settings: an older build edits
// its own file, this one keeps its own. When kName doesn't exist yet,
// kV15Name, then kV14Name, then kV13Name, then kV12Name, then kV11Name, then kV10Name, then kV9Name, then kV8Name, then kPreviousName, then kLegacyName is read once;
// none of them is ever written.
const char kName[] = "methanol-settings-v16.bin";
const char kV15Name[] = "methanol-settings-v15.bin";
const char kV14Name[] = "methanol-settings-v14.bin";
const char kV13Name[] = "methanol-settings-v13.bin";
const char kV12Name[] = "methanol-settings-v12.bin";
const char kV11Name[] = "methanol-settings-v11.bin";
const char kV10Name[] = "methanol-settings-v10.bin";
const char kV9Name[] = "methanol-settings-v9.bin";
const char kV8Name[] = "methanol-settings-v8.bin";
const char kPreviousName[] = "methanol-settings.bin";
const char kLegacyName[] = "methanol-preferences.bin";
// A kName that couldn't be decoded is moved here before it is first replaced
// (one copy, the latest), so a damaged file is never lost to a save.
const char kDamagedName[] = "methanol-settings-v16.damaged";
const char kStage[] = ".methanol-prefs-";
const char kHex[] = "0123456789abcdef";
enum { PathBytes = 512, RandomBytes = 12, StageBytes = sizeof(kStage) + 2 * RandomBytes };

Result result(Status s, int error = 0) { return {s, error}; }

// kName was found but couldn't be decoded at this launch's load.
bool damaged = false;

bool user_launch(Launch launch) {
  const char* launch_env = getenv("NBT_LAUNCH");
  const char* role = getenv("NBT_ROLE");
  return launch == Launch::UserApp && launch_env && !strcmp(launch_env, "user") &&
         (!role || !strcmp(role, "app"));
}

bool canonical_directory(const char* path) {
  if (!path || path[0] != '/' || !path[1]) return false;
  size_t n = 0;
  while (n < PathBytes - StageBytes && path[n]) ++n;
  if (n == PathBytes - StageBytes) return false;
  for (const char* p = path + 1;;) {
    const char* end = strchr(p, '/');
    const size_t size = end ? static_cast<size_t>(end - p) : strlen(p);
    if (!size || (size == 1 && p[0] == '.') || (size == 2 && p[0] == '.' && p[1] == '.')) return false;
    if (!end) return true;
    p = end + 1;
  }
}

bool private_object(const struct stat& st) {
  if (st.st_mode & 0077) return false;
#if !defined(ME_PREFS_MANAGER_QNX6)
  if (st.st_uid != geteuid()) return false;
#endif
  return true;
}

bool private_file(const struct stat& st) {
  if (!S_ISREG(st.st_mode) || !private_object(st)) return false;
#if !defined(ME_PREFS_MANAGER_QNX6)
  if (st.st_nlink != 1) return false;
#endif
  return true;
}

// The QNX6 candidate is opt-in, never selected by target architecture alone.
// Manager supplies its previously validated directory; the documented module
// ABI cannot verify ownership/link identity or do real dirfd-relative calls.
// The native test backend also validates descriptor-relative regular files.
class Directory {
 public:
  Directory() : fd_(-1) {}
  ~Directory() { if (fd_ >= 0) close(fd_); }
  Directory(const Directory&) = delete;
  Directory& operator=(const Directory&) = delete;

  bool attach() {
    const char* env = getenv("NBT_DATA_DIR");
    struct stat st = {};
    if (!canonical_directory(env)) return false;
#if defined(ME_PREFS_MANAGER_QNX6)
    memcpy(root_, env, strlen(env) + 1);
    if (stat(root_, &st)) return false;
#else
    fd_ = open(env, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd_ < 0 || fstat(fd_, &st)) return false;
#endif
    return S_ISDIR(st.st_mode) && private_object(st);
  }

  int status(const char* name, struct stat* st) const {
#if defined(ME_PREFS_MANAGER_QNX6)
    char path[PathBytes]; full(name, path);
    return stat(path, st);
#else
    return fstatat(fd_, name, st, AT_SYMLINK_NOFOLLOW);
#endif
  }

  int open_file(const char* name, int flags) const {
#if defined(ME_PREFS_MANAGER_QNX6)
    char path[PathBytes]; full(name, path);
    return open(path, flags, 0600);
#else
    return openat(fd_, name, flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
#endif
  }

  int replace(const char* stage, const char* name = kName) const {
#if defined(ME_PREFS_MANAGER_QNX6)
    char from[PathBytes], to[PathBytes]; full(stage, from); full(name, to);
    return rename(from, to);
#else
    return renameat(fd_, stage, fd_, name);
#endif
  }

  void remove_stage(const char* stage) const {
#if defined(ME_PREFS_MANAGER_QNX6)
    char path[PathBytes]; full(stage, path);
    (void)unlink(path);
#else
    (void)unlinkat(fd_, stage, 0);
#endif
  }

  int commit_fd(int renamed_fd) const {
#if defined(ME_PREFS_MANAGER_QNX6)
    // QNX's Power-Safe filesystem takes a filesystem-wide snapshot on a
    // regular file fsync. Sync the same open file again AFTER the rename.
    return renamed_fd;
#else
    (void)renamed_fd;
    return fd_;
#endif
  }

 private:
  int fd_;
#if defined(ME_PREFS_MANAGER_QNX6)
  char root_[PathBytes - StageBytes];
  void full(const char* base, char (&out)[PathBytes]) const {
    // Both basenames are fixed/bounded, and attach checked the combined bound.
    const size_t n = strlen(root_);
    memcpy(out, root_, n);
    out[n] = '/';
    memcpy(out + n + 1, base, strlen(base) + 1);
  }
#endif
};

bool supported_size(off_t n) {
  return n == Workspace::PreferenceBytes || n == Workspace::MewEBytes || n == Workspace::MewDBytes || n == Workspace::Mew8Bytes || n == Workspace::Mew5Bytes || n == Workspace::Mew4Bytes ||
         n == Workspace::Mew3Bytes ||
         n == Workspace::LegacyPreferenceBytes ||
         n == ME_PREF_BYTES || n == ME_PREF_V1_BYTES;
}

Result gated_result(const Directory& folder, const char* name = kName) {
  struct stat st = {};
  if (folder.status(name, &st))
    return errno == ENOENT ? result(Status::Missing) : result(Status::IoError, errno);
  return result(private_file(st) ? Status::Ok : Status::UnsafeFile);
}

void archive_pending(Workspace& copy) {
  // The underlying versioned format is unchanged. A planned or matched
  // record can remain visible as history, but is never an active session
  // after restart (including files created by an older writer).
  unsigned n = copy.state.prefs.history_count;
  if (n > ME_HISTORY_COUNT) return;
  for (unsigned i = 0; i < n; ++i) {
    me_fill_record& record = copy.state.prefs.history[i];
    // The car's newest fill stays MATCHED while the record says it is still
    // being checked against the engine's reading after a drive, or that
    // check is set aside until a newer Fill done is known.
    const Workspace::Extras& x = copy.extras();
    if (i == 0 && record.status == ME_FILL_MATCHED && (x.check == 2 || (x.check == 1 && x.prev_valid))) continue;
    if (record.status == ME_FILL_PLANNED || record.status == ME_FILL_MATCHED) {
      record.status = ME_FILL_UNVERIFIED;
      record.measured_mp = 0;
    }
  }
}

int interrupted_sync(int fd) {
  int rc; do { rc = fsync(fd); } while (rc < 0 && errno == EINTR);
  return rc;
}

bool write_all(int fd, const unsigned char* bytes, size_t left) {
  while (left) {
    const ssize_t n = write(fd, bytes, left);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0 || static_cast<size_t>(n) > left) { if (n >= 0) errno = EIO; return false; }
    bytes += n; left -= static_cast<size_t>(n);
  }
  return true;
}

// Random bytes for a unique stage name only: O_EXCL already refuses a name
// that exists. The module runtime has getentropy; the car's QNX 6.5 C library
// (the native build) does not, so read /dev/urandom there, else mix the time,
// the process id and a counter.
bool stage_random(unsigned char* out, size_t size) {
#if defined(ME_NATIVE_QNX)
  const int fd = open("/dev/urandom", O_RDONLY);
  if (fd >= 0) {
    size_t got = 0;
    while (got < size) {
      const ssize_t n = read(fd, out + got, size - got);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) break;
      got += static_cast<size_t>(n);
    }
    close(fd);
    if (got == size) return true;
  }
  static unsigned counter = 0;
  timespec t = {0, 0};
  clock_gettime(CLOCK_MONOTONIC, &t);
  uint64_t x = (uint64_t(t.tv_sec) << 32) ^ uint64_t(t.tv_nsec) ^ (uint64_t(getpid()) << 16) ^ ++counter;
  for (size_t i = 0; i < size; ++i) {
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    out[i] = static_cast<unsigned char>(x >> 24);
  }
  return true;
#else
  return getentropy(out, size) == 0;
#endif
}

int create_stage(const Directory& folder, char (&stage)[StageBytes]) {
  memcpy(stage, kStage, sizeof(kStage));
  for (unsigned attempt = 0; attempt < 8; ++attempt) {
    unsigned char random[RandomBytes];
    if (!stage_random(random, sizeof(random))) return -1;
    size_t at = sizeof(kStage) - 1;
    for (unsigned i = 0; i < RandomBytes; ++i) {
      stage[at++] = kHex[random[i] >> 4]; stage[at++] = kHex[random[i] & 15u];
    }
    stage[at] = '\0';
    const int fd = folder.open_file(stage, O_CREAT | O_EXCL | O_WRONLY);
    if (fd >= 0 || errno != EEXIST) return fd;
  }
  return -1;
}

// Copies kName to kDamagedName through a stage file; 0 or an errno value.
int keep_damaged(const Directory& folder) {
  const int in = folder.open_file(kName, O_RDONLY);
  if (in < 0) return errno ? errno : EIO;
  char stage[StageBytes];
  const int out = create_stage(folder, stage);
  if (out < 0) { const int failure = errno ? errno : EIO; (void)close(in); return failure; }
  int failure = 0;
  unsigned char block[512];
  for (;;) {
    const ssize_t n = read(in, block, sizeof(block));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 || static_cast<size_t>(n) > sizeof(block)) { failure = n < 0 && errno ? errno : EIO; break; }
    if (!n) break;
    if (!write_all(out, block, static_cast<size_t>(n))) { failure = errno ? errno : EIO; break; }
  }
  if (!failure && interrupted_sync(out)) failure = errno ? errno : EIO;
  if (close(out) && !failure) failure = errno ? errno : EIO;
  (void)close(in);
  if (!failure && folder.replace(stage, kDamagedName)) failure = errno ? errno : EIO;
  if (failure) folder.remove_stage(stage);
  return failure;
}

}  // namespace

Result load(Launch launch, Workspace& startup) {
  if (!user_launch(launch)) return result(Status::Disabled);
  // Do not replace preferences in an active fueling/verification session.
  const me_state& old = startup.state;
  if (old.opened || old.visible || old.focused ||
      old.blocked || old.locked || old.verifying || old.last_frame ||
      old.active_confirmed || old.tank_confirmed || old.pump_confirmed)
    return result(Status::AlreadyRunning);
  Directory folder;
  if (!folder.attach()) return result(Status::InvalidDirectory);
  const char* name = kName;
  damaged = false;
  Result entry = gated_result(folder);
  if (entry.status == Status::Missing) { name = kV15Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV14Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV13Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV12Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV11Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV10Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV9Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kV8Name; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kPreviousName; entry = gated_result(folder, name); }
  if (entry.status == Status::Missing) { name = kLegacyName; entry = gated_result(folder, name); }
  if (entry.status != Status::Ok) return entry;
  const int fd = folder.open_file(name, O_RDONLY);
  if (fd < 0) return result(Status::IoError, errno);
  unsigned char file[Workspace::PreferenceBytes + 1];
  size_t obtained = 0;
  struct stat st = {};
  if (fstat(fd, &st)) entry = result(Status::IoError, errno);
  else if (!private_file(st)) entry = result(Status::UnsafeFile);
  else if (!supported_size(st.st_size)) { entry = result(Status::InvalidPreferences); damaged = name == kName; }
  while (entry.status == Status::Ok && obtained < sizeof(file)) {
    const ssize_t n = read(fd, file + obtained, sizeof(file) - obtained);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 || static_cast<size_t>(n) > sizeof(file) - obtained) {
      entry = result(Status::IoError, n < 0 ? errno : EIO); break;
    }
    if (!n) break;
    obtained += static_cast<size_t>(n);
  }
  if (close(fd) && entry.status == Status::Ok) entry = result(Status::IoError, errno);
  if (entry.status != Status::Ok) return entry;
  Workspace decoded;
  if (obtained != static_cast<size_t>(st.st_size) || !decoded.decode(file, obtained)) {
    damaged = name == kName;
    return result(Status::InvalidPreferences);
  }
  archive_pending(decoded);
  // Decode into the live instance only after validating the entire file.
  startup = decoded;
  return result(Status::Ok);
}

Result save(Launch launch, const Workspace& current) {
  if (!user_launch(launch)) return result(Status::Disabled);
  Workspace clean = current;
  unsigned char bytes[Workspace::PreferenceBytes];
  if (!me_prefs_valid(&clean.prefs())) return result(Status::InvalidPreferences);
  archive_pending(clean);
  if (!clean.encode(bytes, sizeof(bytes))) return result(Status::InvalidPreferences);
  Directory folder;
  if (!folder.attach()) return result(Status::InvalidDirectory);
  const Result entry = gated_result(folder);
  if (entry.status != Status::Ok && entry.status != Status::Missing) return entry;
  // The damaged file this launch found: a copy is kept aside before the new
  // record replaces it. kName itself stays until then, so a save that fails
  // (or power lost) never lets the next launch fall back to an older file.
  if (damaged && entry.status == Status::Ok) {
    const int failure = keep_damaged(folder);
    if (failure) return result(Status::IoError, failure);
    damaged = false;
  }
  char stage[StageBytes];
  const int fd = create_stage(folder, stage);
  if (fd < 0) return result(Status::IoError, errno);
  if (!write_all(fd, bytes, sizeof(bytes)) || interrupted_sync(fd) || folder.replace(stage)) {
    const int failure = errno;
    (void)close(fd);
    folder.remove_stage(stage);
    return result(Status::IoError, failure);
  }
  // Rename succeeded and the new data may already be visible. Never roll it
  // back or falsely report "saved" when the final barrier/close fails.
  int failure = interrupted_sync(folder.commit_fd(fd)) ? errno : 0;
  if (close(fd) && !failure) failure = errno;
  return failure ? result(Status::CommitUncertain, failure) : result(Status::Ok);
}

}  // namespace preference_store
}  // namespace methanol

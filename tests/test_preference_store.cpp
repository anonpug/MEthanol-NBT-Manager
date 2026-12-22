// SPDX-License-Identifier: MPL-2.0
#include "preference_store.hpp"
#include "workspace.hpp"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

using methanol::Workspace;
using namespace methanol::preference_store;

namespace {

enum Fault { None, ShortAndInterrupted, NoSpace, SyncBefore, RenameFailed, SyncAfter };
Fault fault = None;
bool watching = false;
unsigned writes = 0, syncs = 0, renames = 0;
int staged_fd = -1;
// The file this build writes, and the one 0.4.0-beta.3 and older wrote (read
// once, when the new one doesn't exist yet; never written).
const char kFile[] = "methanol-settings-v16.bin";
const char kV15File[] = "methanol-settings-v15.bin";  // 0.5.0-beta.3 to beta.5
const char kV14File[] = "methanol-settings-v14.bin";  // before mid-fill correction (never released)
const char kV13File[] = "methanol-settings-v13.bin";  // 0.4.0-beta.14 to 0.5.0-beta.2
const char kV12File[] = "methanol-settings-v12.bin";  // 0.4.0-beta.13
const char kV11File[] = "methanol-settings-v11.bin";  // 0.4.0-beta.11 and beta.12
const char kV10File[] = "methanol-settings-v10.bin";  // 0.4.0-beta.10
const char kV9File[] = "methanol-settings-v9.bin";  // 0.4.0-beta.8 and beta.9
const char kV8File[] = "methanol-settings-v8.bin";  // 0.4.0-beta.5 to beta.7
const char kPreviousFile[] = "methanol-settings.bin";  // 0.4.0-beta.4
const char kLegacyFile[] = "methanol-preferences.bin";

void record(Fault inject) {
  fault = inject;
  watching = true;
  writes = syncs = renames = 0;
  staged_fd = -1;
}

int rename_probe() {
  if (!watching) return 0;
  assert(syncs == 1 && ++renames == 1);
  if (fault == RenameFailed) { errno = EIO; return -1; }
  return 0;
}

void output(const char* path, const unsigned char* bytes, size_t n) {
  const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  assert(fd >= 0 && write(fd, bytes, n) == static_cast<ssize_t>(n) && !close(fd));
}

void contents(const char* path, const char* expected) {
  char buf[24] = {};
  const int fd = open(path, O_RDONLY);
  assert(fd >= 0);
  const ssize_t n = read(fd, buf, sizeof(buf) - 1);
  assert(n >= 0 && !close(fd) && !strcmp(buf, expected));
}

void no_staged_entries(const char* dir) {
  DIR* list = opendir(dir);
  assert(list);
  for (struct dirent* e; (e = readdir(list));)
    assert(strncmp(e->d_name, ".methanol-prefs-", strlen(".methanol-prefs-")));
  assert(!closedir(list));
}

Workspace disk_state() {
  Workspace loaded;
  assert(load(Launch::UserApp, loaded).status == Status::Ok);
  return loaded;
}

}  // namespace

extern "C" ssize_t __real_write(int fd, const void* data, size_t length);
extern "C" ssize_t __wrap_write(int fd, const void* data, size_t length) {
  if (!watching) return __real_write(fd, data, length);
  ++writes;
  if (fault == ShortAndInterrupted && writes == 1) { errno = EINTR; return -1; }
  if (fault == ShortAndInterrupted && length > 6) return __real_write(fd, data, 6);
  if (fault == NoSpace) {
    if (writes == 1 && length > 3) return __real_write(fd, data, 3);
    errno = ENOSPC; return -1;
  }
  return __real_write(fd, data, length);
}

extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  if (!watching) return __real_fsync(fd);
  assert(writes && ++syncs <= 2);
  struct stat st;
  assert(!fstat(fd, &st));
  if (syncs == 1) {
    assert(!renames && S_ISREG(st.st_mode));
    staged_fd = fd;
    if (fault == SyncBefore) { errno = EIO; return -1; }
  } else {
    assert(renames == 1);
#if defined(ME_PREFS_MANAGER_QNX6)
    assert(S_ISREG(st.st_mode) && fd == staged_fd);
#else
    assert(S_ISDIR(st.st_mode) && fd != staged_fd);
#endif
    if (fault == SyncAfter) { errno = EIO; return -1; }
  }
  return __real_fsync(fd);
}

#if defined(ME_PREFS_MANAGER_QNX6)
extern "C" int __real_rename(const char*, const char*);
extern "C" int __wrap_rename(const char* from, const char* to) {
  if (rename_probe()) return -1;
  return __real_rename(from, to);
}
#else
extern "C" int __real_renameat(int, const char*, int, const char*);
extern "C" int __wrap_renameat(int oldfd, const char* from, int newfd, const char* to) {
  if (rename_probe()) return -1;
  assert(oldfd == newfd);
  return __real_renameat(oldfd, from, newfd, to);
}
#endif

int main() {
  char dir[] = "/tmp/MEthanol-pref-test.XXXXXX";
  assert(mkdtemp(dir));
  char file[128], legacy[128], previous[128], v8[128], v9[128], v10[128], v11[128], v12[128], v13[128], v14[128], v15[128], reserved[128], bad_dir[128];
  assert(snprintf(file, sizeof(file), "%s/%s", dir, kFile) > 0);
  assert(snprintf(legacy, sizeof(legacy), "%s/%s", dir, kLegacyFile) > 0);
  assert(snprintf(previous, sizeof(previous), "%s/%s", dir, kPreviousFile) > 0);
  assert(snprintf(v8, sizeof(v8), "%s/%s", dir, kV8File) > 0);
  assert(snprintf(v9, sizeof(v9), "%s/%s", dir, kV9File) > 0);
  assert(snprintf(v10, sizeof(v10), "%s/%s", dir, kV10File) > 0);
  assert(snprintf(v11, sizeof(v11), "%s/%s", dir, kV11File) > 0);
  assert(snprintf(v12, sizeof(v12), "%s/%s", dir, kV12File) > 0);
  assert(snprintf(v13, sizeof(v13), "%s/%s", dir, kV13File) > 0);
  assert(snprintf(v15, sizeof(v15), "%s/%s", dir, kV15File) > 0);
  assert(snprintf(v14, sizeof(v14), "%s/%s", dir, kV14File) > 0);
  assert(snprintf(reserved, sizeof(reserved), "%s/settings", dir) > 0);
  assert(snprintf(bad_dir, sizeof(bad_dir), "%s/.", dir) > 0);
  const unsigned char manager_settings[] = "NBTVALUES1\n";
  output(reserved, manager_settings, sizeof(manager_settings) - 1);

  Workspace preferences;
  preferences.state.prefs.capacity = 60;
  preferences.state.prefs.units = 1;
  preferences.state.prefs.history_count = 2;
  preferences.state.prefs.history[0] = {9000, 6000, 31000, 0, ME_FILL_MATCHED};
  preferences.state.prefs.history[1] = {8000, 5000, 30000, 30200, ME_FILL_VERIFIED};
  preferences.state.active_confirmed = 1;
  preferences.state.pump_confirmed = 1;
  preferences.state.tank_confirmed = 1;
  preferences.state.verifying = 1;
  Workspace startup;
  assert(!setenv("NBT_DATA_DIR", dir, 1));
  assert(!setenv("NBT_ROLE", "app", 1) && !setenv("NBT_LAUNCH", "check", 1));
  record(None);
  assert(load(Launch::UserApp, startup).status == Status::Disabled);
  assert(save(Launch::UserApp, preferences).status == Status::Disabled);
  assert(writes == 0 && syncs == 0 && renames == 0);
  assert(access(file, F_OK) == -1 && errno == ENOENT);
  assert(!unsetenv("NBT_LAUNCH"));
  assert(save(Launch::UserApp, preferences).status == Status::Disabled);
  assert(!setenv("NBT_LAUNCH", "user", 1) && !setenv("NBT_ROLE", "service", 1));
  assert(save(Launch::UserApp, preferences).status == Status::Disabled);
  assert(!setenv("NBT_ROLE", "app", 1));
  assert(save(Launch::Disabled, preferences).status == Status::Disabled);
  assert(!setenv("NBT_DATA_DIR", bad_dir, 1));
  assert(save(Launch::UserApp, preferences).status == Status::InvalidDirectory);
  assert(!setenv("NBT_DATA_DIR", dir, 1));
  assert(load(Launch::UserApp, startup).status == Status::Missing);
  assert(save(Launch::UserApp, preferences).status == Status::Ok);
  assert(writes > 0 && syncs == 2 && renames == 1);
  watching = false;
  assert(load(Launch::UserApp, startup).status == Status::Ok);
  assert(startup.prefs().capacity == 60 && !startup.gallons());
  assert(startup.prefs().history[0].status == ME_FILL_UNVERIFIED);
  assert(startup.prefs().history[1].status == ME_FILL_VERIFIED);
  assert(startup.prefs().history[1].measured_mp == 30200);
  assert(!startup.state.active_confirmed && !startup.state.pump_confirmed &&
         !startup.state.tank_confirmed && !startup.state.verifying);
  assert(preferences.prefs().history[0].status == ME_FILL_MATCHED);
  struct stat st;
  assert(!stat(file, &st) && S_ISREG(st.st_mode) && (st.st_mode & 0777) == 0600);
  assert(load(Launch::UserApp, preferences).status == Status::AlreadyRunning);

  // Existing versioned files with pending history are read but not reactivated.
  unsigned char encoded[Workspace::PreferenceBytes];
  assert(preferences.encode(encoded, sizeof(encoded)));
  output(file, encoded, sizeof(encoded));
  assert(disk_state().prefs().history[0].status == ME_FILL_UNVERIFIED);
  // ...except the newest fill while the record says the car is still checking it
  // against the engine's reading after a drive.
  {
    Workspace checking = preferences;
    Workspace::Extras x = checking.extras();
    x.check = 2;
    checking.set_extras(x);
    unsigned char kept[Workspace::PreferenceBytes];
    assert(checking.encode(kept, sizeof(kept)));
    output(file, kept, sizeof(kept));
    const Workspace back = disk_state();
    assert(back.prefs().history[0].status == ME_FILL_MATCHED && back.extras().check == 2);
    assert(back.prefs().history[1].status == ME_FILL_VERIFIED);
    // ...and while that check is set aside for a newer Fill done not yet known.
    x.check = 1; x.prev_valid = true; x.prev_target = 40;
    checking.set_extras(x);
    assert(checking.encode(kept, sizeof(kept)));
    output(file, kept, sizeof(kept));
    const Workspace aside = disk_state();
    assert(aside.prefs().history[0].status == ME_FILL_MATCHED && aside.extras().prev_valid);
    // A MEW5 file (no set-aside check) still loads.
    unsigned char m5[Workspace::Mew5Bytes];
    x.check = 2; x.prev_valid = false; checking.set_extras(x);
    assert(checking.encode(kept, sizeof(kept)));
    memcpy(m5, kept, sizeof(m5) - 4);
    memcpy(m5, "MEW5", 4);
    memset(m5 + Workspace::Mew4Bytes - 4 + 60, 0, 4);  // MEW5 kept no station with the suggestion
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < sizeof(m5) - 4; ++i) { h ^= m5[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) m5[sizeof(m5) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(file, m5, sizeof(m5));
    const Workspace five = disk_state();
    assert(five.prefs().history[0].status == ME_FILL_MATCHED && five.extras().check == 2);
  }
  unsigned char old_bare[ME_PREF_BYTES];
  assert(me_encode_prefs(&preferences.prefs(), old_bare));
  output(file, old_bare, sizeof(old_bare));
  assert(disk_state().prefs().history[0].status == ME_FILL_UNVERIFIED);
  output(file, encoded, 12);
  assert(load(Launch::UserApp, startup).status == Status::InvalidPreferences);
  assert(startup.prefs().capacity == 60);
  encoded[Workspace::PreferenceBytes - 1] ^= 0xff;
  output(file, encoded, sizeof(encoded));
  assert(load(Launch::UserApp, startup).status == Status::InvalidPreferences);
  assert(!chmod(file, 0644));
  assert(load(Launch::UserApp, startup).status == Status::UnsafeFile);
  assert(save(Launch::UserApp, preferences).status == Status::UnsafeFile);
  assert(!chmod(file, 0600));
  assert(save(Launch::UserApp, preferences).status == Status::Ok);
  {  // a file that can't be decoded is kept aside (as .damaged) by the first save after it
    char damaged[1024];
    snprintf(damaged, sizeof damaged, "%s/methanol-settings-v16.damaged", dir);
    output(file, encoded, sizeof(encoded));
    assert(load(Launch::UserApp, startup).status == Status::InvalidPreferences);
    // A save that fails leaves the damaged file where it is: the next launch
    // still finds it, never an older version's file instead.
    const Fault failing[] = {NoSpace, SyncBefore, RenameFailed};
    for (Fault inject : failing) {
      record(inject);
      const Result failure = save(Launch::UserApp, preferences);
      watching = false;
      assert(failure.status == Status::IoError);
      no_staged_entries(dir);
      assert(load(Launch::UserApp, startup).status == Status::InvalidPreferences);
    }
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    unsigned char kept[sizeof(encoded)];
    const int fd = open(damaged, O_RDONLY);
    assert(fd >= 0 && read(fd, kept, sizeof kept) == static_cast<ssize_t>(sizeof kept) && !close(fd));
    assert(!memcmp(kept, encoded, sizeof kept));
    assert(disk_state().prefs().capacity == preferences.prefs().capacity);
    assert(!unlink(damaged));
    assert(save(Launch::UserApp, preferences).status == Status::Ok);  // only once
    struct stat st;
    assert(stat(damaged, &st) && errno == ENOENT);
  }

  preferences.state.prefs.capacity = 62;
  const Fault pre_commit_faults[] = {NoSpace, SyncBefore, RenameFailed};
  for (Fault inject : pre_commit_faults) {
    record(inject);
    const Result failure = save(Launch::UserApp, preferences);
    watching = false;
    assert(failure.status == Status::IoError);
    assert(failure.error == (inject == NoSpace ? ENOSPC : EIO));
    assert(disk_state().prefs().capacity == 60);
    no_staged_entries(dir);
  }
  record(SyncAfter);
  const Result uncertain = save(Launch::UserApp, preferences);
  watching = false;
  assert(uncertain.status == Status::CommitUncertain && uncertain.error == EIO);
  assert(disk_state().prefs().capacity == 62);  // rename committed; durability uncertain

  preferences.state.prefs.capacity = 64;
  record(ShortAndInterrupted);
  assert(save(Launch::UserApp, preferences).status == Status::Ok);
  watching = false;
  assert(writes > 2 && syncs == 2 && renames == 1);
  assert(disk_state().prefs().capacity == 64);
  contents(reserved, "NBTVALUES1\n");
  no_staged_entries(dir);

  // Settings from 0.4.0-beta.3 or older (the old file only) load once; saves
  // go to the new file and leave the old one as it was, so an older build
  // rolled back to keeps its own file, and its edits there never overwrite
  // what this build saved.
  assert(!unlink(file));
  {
    Workspace old_build = preferences;
    old_build.state.prefs.capacity = 70;
    unsigned char rec[Workspace::PreferenceBytes];
    assert(old_build.encode(rec, sizeof(rec)));
    output(legacy, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 70);
    preferences.state.prefs.capacity = 72;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 72);
    struct stat old_st;
    assert(!stat(legacy, &old_st) && old_st.st_size == static_cast<off_t>(sizeof(rec)));
    {  // the old file is unchanged by that save
      unsigned char back[Workspace::PreferenceBytes];
      const int fd = open(legacy, O_RDONLY);
      assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
      assert(!memcmp(back, rec, sizeof(rec)));
    }
    // An older build edits its own file after a rollback.
    old_build.state.prefs.capacity = 50;
    old_build.state.prefs.history_count = 0;
    assert(old_build.encode(rec, sizeof(rec)));
    output(legacy, rec, sizeof(rec));
    const Workspace after = disk_state();
    assert(after.prefs().capacity == 72 && after.prefs().history_count == 2);
  }
  // Settings from 0.4.0-beta.4 (its own file) load once, ahead of the
  // oldest file; saves go to this build's file, and beta.4's later edits to
  // its file never overwrite them.
  assert(!unlink(file));
  {
    Workspace beta4 = preferences;
    beta4.state.prefs.capacity = 66;
    unsigned char rec[Workspace::PreferenceBytes];
    assert(beta4.encode(rec, sizeof(rec)));
    output(previous, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 66);
    preferences.state.prefs.capacity = 68;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 68);
    {  // beta.4's file is unchanged by that save
      unsigned char back[Workspace::PreferenceBytes];
      const int fd = open(previous, O_RDONLY);
      assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
      assert(!memcmp(back, rec, sizeof(rec)));
    }
    beta4.state.prefs.capacity = 50;
    assert(beta4.encode(rec, sizeof(rec)));
    output(previous, rec, sizeof(rec));
    assert(disk_state().prefs().capacity == 68);
  }
  // Settings from 0.4.0-beta.5 to beta.7 (MEW8, their own file) load once,
  // ahead of beta.4's; saves go to this build's file, and that file is
  // never written.
  assert(!unlink(file));
  {
    Workspace beta7 = preferences;
    beta7.state.prefs.capacity = 72;
    unsigned char full_rec[Workspace::PreferenceBytes];
    assert(beta7.encode(full_rec, sizeof(full_rec)));
    // MEW8 is this record without its last eight words, sealed as MEW8.
    unsigned char rec[Workspace::Mew8Bytes];
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEW8", 4);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v8, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 72);
    preferences.state.prefs.capacity = 74;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 74);
    unsigned char back[Workspace::Mew8Bytes];
    const int fd = open(v8, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // Settings from 0.4.0-beta.8 and beta.9 (MEW9, their own file) load once,
  // ahead of beta.7's; saves go to this build's file (MEWB), and that file is
  // never written.
  assert(!unlink(file));
  {
    Workspace beta9 = preferences;
    beta9.state.prefs.capacity = 76;
    // Its layout is this build's without the words added since.
    unsigned char full_rec[Workspace::PreferenceBytes], rec[Workspace::MewDBytes];
    assert(beta9.encode(full_rec, sizeof(full_rec)));
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEW9", 4);                     // the same layout, sealed as MEW9
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v9, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 76);
    assert(!startup.fill_memo().v10);
    preferences.state.prefs.capacity = 78;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 78 && disk_state().fill_memo().v13);
    unsigned char back[Workspace::MewDBytes];
    const int fd = open(v9, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // Settings from 0.4.0-beta.10 (MEWA, its own file) load once, ahead of
  // beta.9's; this build saves MEWB to its own file and never writes MEWA's.
  assert(!unlink(file));
  {
    Workspace beta10 = preferences;
    beta10.state.prefs.capacity = 80;
    // Its layout is this build's without the words added since.
    unsigned char full_rec[Workspace::PreferenceBytes], rec[Workspace::MewDBytes];
    assert(beta10.encode(full_rec, sizeof(full_rec)));
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEWA", 4);                     // the same layout, sealed as MEWA
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v10, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 80);
    assert(startup.fill_memo().v10 && !startup.fill_memo().v11);
    preferences.state.prefs.capacity = 82;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 82 && disk_state().fill_memo().v13);
    unsigned char back[Workspace::MewDBytes];
    const int fd = open(v10, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // Settings from 0.4.0-beta.11 or beta.12 (MEWB, its own file) load once,
  // ahead of beta.10's; this build saves MEWC to its own file and never
  // writes MEWB's. A MEWB record is not taken as this build's own (v12).
  assert(!unlink(file));
  {
    Workspace beta12 = preferences;
    beta12.state.prefs.capacity = 84;
    // Its layout is this build's without the words added since.
    unsigned char full_rec[Workspace::PreferenceBytes], rec[Workspace::MewDBytes];
    assert(beta12.encode(full_rec, sizeof(full_rec)));
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEWB", 4);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v11, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 84);
    assert(startup.fill_memo().v11 && !startup.fill_memo().v12 && !startup.fill_memo().v13);
    preferences.state.prefs.capacity = 86;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 86 && disk_state().fill_memo().v13);
    unsigned char back[Workspace::MewDBytes];
    const int fd = open(v11, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // Settings from 0.4.0-beta.13 (MEWC, its own file) load once, ahead of
  // beta.12's; this build saves MEWD (with its level word) to its own file.
  assert(!unlink(file));
  {
    Workspace beta13 = preferences;
    beta13.state.prefs.capacity = 88;
    // Its layout is this build's without the words added since.
    unsigned char full_rec[Workspace::PreferenceBytes], rec[Workspace::MewDBytes];
    assert(beta13.encode(full_rec, sizeof(full_rec)));
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEWC", 4);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v12, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 88);
    assert(startup.fill_memo().v12 && !startup.fill_memo().v13);
    preferences.state.prefs.capacity = 90;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 90 && disk_state().fill_memo().v13);
    unsigned char back[Workspace::MewDBytes];
    const int fd = open(v12, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // Settings from 0.4.0-beta.14 to 0.5.0-beta.2 (MEWD, their own file) load
  // once, ahead of beta.13's; this build saves MEWE to its own file.
  assert(!unlink(file));
  {
    Workspace beta2 = preferences;
    beta2.state.prefs.capacity = 92;
    // Its layout is this build's without the words added since.
    unsigned char full_rec[Workspace::PreferenceBytes], rec[Workspace::MewDBytes];
    assert(beta2.encode(full_rec, sizeof(full_rec)));
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEWD", 4);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v13, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 92);
    assert(startup.fill_memo().v13 && !startup.fill_memo().v14);
    preferences.state.prefs.capacity = 94;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 94 && disk_state().fill_memo().v14);
    unsigned char back[Workspace::MewDBytes];
    const int fd = open(v13, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // The same for a MEWE record: it loads once, ahead of MEWD's, with no
  // correction; this build saves MEWF to its own file.
  assert(!unlink(file));
  {
    Workspace mewe = preferences;
    mewe.state.prefs.capacity = 96;
    // Its layout is this build's without the words added since.
    unsigned char full_rec[Workspace::PreferenceBytes], rec[Workspace::MewEBytes];
    assert(mewe.encode(full_rec, sizeof(full_rec)));
    memcpy(rec, full_rec, sizeof(rec) - 4);
    memcpy(rec, "MEWE", 4);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(rec) - 4; ++i) { h ^= rec[i]; h *= 16777619u; }
    for (unsigned i = 0; i < 4; ++i) rec[sizeof(rec) - 4 + i] = (unsigned char)(h >> (i * 8));
    output(v14, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 96);
    assert(startup.fill_memo().v14 && !startup.fill_memo().fix);
    preferences.state.prefs.capacity = 98;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 98 && disk_state().fill_memo().v14);
    unsigned char back[Workspace::MewEBytes];
    const int fd = open(v14, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  // The same for 0.5.0-beta.5's file: it loads once, ahead of the older ones,
  // and stays as it was. That build refuses a record with a pump blend marked
  // as confirmed, so going back to it must find its own.
  assert(!unlink(file));
  {
    Workspace beta5 = preferences;
    beta5.state.prefs.capacity = 97;
    unsigned char rec[Workspace::PreferenceBytes], back[Workspace::PreferenceBytes];
    assert(beta5.encode(rec, sizeof(rec)));
    output(v15, rec, sizeof(rec));
    assert(load(Launch::UserApp, startup).status == Status::Ok && startup.prefs().capacity == 97);
    assert(!startup.fill_memo().pumps_confirmed);
    Workspace::FillMemo m = preferences.fill_memo(); m.pumps_confirmed = 63;
    preferences.set_fill_memo(m); preferences.state.prefs.capacity = 99;
    assert(save(Launch::UserApp, preferences).status == Status::Ok);
    assert(disk_state().prefs().capacity == 99 && disk_state().fill_memo().pumps_confirmed == 63);
    const int fd = open(v15, O_RDONLY);
    assert(fd >= 0 && read(fd, back, sizeof(back)) == static_cast<ssize_t>(sizeof(back)) && !close(fd));
    assert(!memcmp(back, rec, sizeof(rec)));
  }
  assert(!unlink(file) && !unlink(legacy) && !unlink(previous) && !unlink(v8) && !unlink(v9) && !unlink(v10) && !unlink(v11) && !unlink(v12) && !unlink(v13) && !unlink(v14) && !unlink(v15) && !unlink(reserved) && !rmdir(dir));
  puts("MEthanol preference storage tests passed");
}

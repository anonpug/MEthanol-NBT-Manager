// SPDX-License-Identifier: MPL-2.0
#ifndef ME_PREFERENCE_STORE_HPP
#define ME_PREFERENCE_STORE_HPP

namespace methanol {
struct Workspace;

namespace preference_store {

enum class Launch { Disabled, UserApp };
enum class Status { Ok, Disabled, Missing, InvalidDirectory, UnsafeFile,
                    InvalidPreferences, AlreadyRunning, IoError, CommitUncertain };

struct Result {
  Status status;
  int error;  // errno for I/O failures; otherwise 0
};

// Call load before any observation/confirmation. The caller supplies UserApp
// only for the foreground, non-check Manager lifecycle. The implementation
// also checks NBT_LAUNCH / NBT_ROLE and never falls back to another directory.
Result load(Launch launch, Workspace& startup);
Result save(Launch launch, const Workspace& current);

}  // namespace preference_store
}  // namespace methanol
#endif

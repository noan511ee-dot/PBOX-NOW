// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

namespace profiles {
inline constexpr unsigned kPbkdf2Iterations = 120000;
inline constexpr std::size_t kSaltBytes = 16;
inline constexpr std::size_t kHashBytes = 32;

struct Entry {
    std::string id;
    std::string name;
    bool hasPin = false;
};

// root defaults to /data/pbox-now/profiles. Methods return false on any
// malformed input, unsafe filesystem object, or I/O/crypto failure.
class Store {
public:
    explicit Store(std::string root = "/data/pbox-now/profiles");
    bool list(std::vector<Entry>& result) const;
    bool create(const std::string& name, const std::string& pin, std::string& id);
    bool rename(const std::string& id, const std::string& name);
    bool remove(const std::string& id);
    bool verifyPin(const std::string& id, const std::string& pin) const;
    bool setPin(const std::string& id, const std::string& pin);
    bool rememberSelection(const std::string& id);
    bool lastSelection(std::string& id) const;
    // Whether this profile has already dismissed the post-login welcome/support splash.
    // Missing marker (including every profile created before this feature existed) means
    // "not seen yet", so the splash still shows exactly once for those accounts too.
    bool hasSeenWelcome(const std::string& id) const;
    bool markWelcomeSeen(const std::string& id);
    static bool validId(const std::string& id);
    static bool validName(const std::string& name);
private:
    std::string root_;
};
} // namespace profiles

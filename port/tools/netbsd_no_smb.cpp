// SPDX-License-Identifier: GPL-2.0-or-later
// tools/host_smb.h without libsmb2: on NetBSD no server can be reached yet.
#include "host_smb.h"
namespace HostSmb
{
U Shares(const std::string &, const Login &, std::vector<ShareInfo> &, U) { return BadNetPath; }
std::unique_ptr<Volume::Backend> Open(const std::string &, const std::string &, const std::string &, const Login &, U &error, U)
{
    error = BadNetPath;
    return nullptr;
}
std::string FromGuest(const std::string &s) { return s; }
std::string ToGuest(const std::string &s) { return s; }
} // namespace HostSmb

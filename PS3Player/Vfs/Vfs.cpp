#include <PS3Player/Vfs/Vfs.h>
#include <algorithm>

bool
normalizePath(const std::string& in, std::string& out) {
    std::vector<std::string> parts;
    size_t i{ 0 };

    while (i < in.size()) {
        while (i < in.size() && in[i] == '/')
            ++i;

        size_t start{ i };
        while (i < in.size() && in[i] != '/')
            ++i;

        if (i == start)
            break;

        std::string comp{ in.substr(start, i - start) };

        if (comp == ".")
            continue;

        if (comp == "..") {
            if (parts.empty())
                return false;   // escapes the root
            parts.pop_back();
            continue;
        }

        parts.push_back(std::move(comp));
    }

    out.clear();
    for (const std::string& p : parts) {
        out += '/';
        out += p;
    }

    return true;
}

bool
prefixMatches(const std::string& prefix, const std::string& path)
{
    if (path.size() < prefix.size())
        return false;
    if (path.compare(0, prefix.size(), prefix) != 0)
        return false;
    return path.size() == prefix.size() || path[prefix.size()] == '/';
}

bool
Vfs::Mount(std::string prefix, std::unique_ptr<IFileSystem> fs) {
    if (!fs)
        return false;

    std::string norm;
    if (!normalizePath(prefix, norm))
        return false;

    // Remounting the same prefix replaces the old backend.
    for (Mnt& m : mMounts) {
        if (m.prefix == norm) {
            m.fs = std::move(fs);
            return true;
        }
    }

    mMounts.push_back(Mnt{ std::move(norm), std::move(fs) });

    // Longest prefix first, so Resolve() can simply take the first match.
    std::stable_sort(mMounts.begin(), mMounts.end(),
        [](const Mnt& a, const Mnt& b) { return a.prefix.size() > b.prefix.size(); });

    return true;
}

CellErr
Vfs::Open(
    const char* guestPath,
    uint32_t openFlags,
    std::unique_ptr<IFile>& outFile) {
    outFile.reset();
    if (!guestPath) return CELL_EINVAL;

    std::string rel;
    IFileSystem* fs{ Resolve(guestPath, rel) };
    if (!fs) return CELL_ENOENT;

    return fs->Open(rel.c_str(), openFlags, outFile);
}

CellErr
Vfs::Stat(const char* guestPath, VfsStat& out) {
    if (!guestPath) return CELL_EINVAL;

    std::string rel;
    IFileSystem* fs{ Resolve(guestPath, rel) };
    if (!fs) return CELL_ENOENT;

    return fs->Stat(rel, out) ? CELL_OK : CELL_ENOENT;
}

CellErr
Vfs::ReadDir(const char* guestPath, std::vector<std::string>& out) {
    out.clear();
    if (!guestPath) return CELL_EINVAL;

    std::string rel;
    IFileSystem* fs{ Resolve(guestPath, rel) };
    if (!fs) return CELL_ENOENT;

    return fs->ReadDir(rel, out) ? CELL_OK : CELL_ENOENT;
}

CellErr
Vfs::Mkdir(const char* guestPath, uint32_t mode) {
    if (!guestPath) return CELL_EINVAL;

    std::string rel;
    IFileSystem* fs{ Resolve(guestPath, rel) };
    if (!fs) return CELL_ENOENT;

    if (rel == "/") return CELL_EEXIST;   // the mount root itself
    return fs->Mkdir(rel.c_str(), mode);
}

CellErr
Vfs::Rmdir(const char* guestPath) {
    if (!guestPath) return CELL_EINVAL;

    std::string rel;
    IFileSystem* fs{ Resolve(guestPath, rel) };
    if (!fs) return CELL_ENOENT;

    if (rel == "/") return CELL_EBUSY;    // can't remove a mount point
    return fs->Rmdir(rel.c_str());
}

CellErr
Vfs::Unlink(const char* guestPath) {
    if (!guestPath) return CELL_EINVAL;

    std::string rel;
    IFileSystem* fs{ Resolve(guestPath, rel) };
    if (!fs) return CELL_ENOENT;

    if (rel == "/") return CELL_EISDIR;
    return fs->Unlink(rel.c_str());
}

CellErr
Vfs::Rename(const char* from, const char* to) {
    if (!from || !to) return CELL_EINVAL;

    std::string relFrom, relTo;
    IFileSystem* fsFrom{ Resolve(from, relFrom) };
    IFileSystem* fsTo{ Resolve(to, relTo) };
    if (!fsFrom || !fsTo) return CELL_ENOENT;

    if (fsFrom != fsTo) return CELL_EXDEV;   // cross-mount rename
    if (relFrom == "/" || relTo == "/") return CELL_EBUSY;

    return fsFrom->Rename(relFrom.c_str(), relTo.c_str());
}

IFileSystem*
Vfs::Resolve(const std::string& guestPath, std::string& relPath) {
    std::string norm;
    if (!normalizePath(guestPath, norm))
        return nullptr;

    for (Mnt& m : mMounts) {
        if (prefixMatches(m.prefix, norm)) {
            relPath = norm.substr(m.prefix.size());
            if (relPath.empty())
                relPath = "/";
            return m.fs.get();
        }
    }

    return nullptr;
}

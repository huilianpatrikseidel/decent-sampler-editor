#include "DatabaseManager.h"

#include <cstdio>
#include <sqlite3.h>

#include "common/PlatformPaths.h"
#include "common/Utf8.h"

namespace {

std::string colText(sqlite3_stmt* stmt, int col) {
    const unsigned char* txt = sqlite3_column_text(stmt, col);
    const int len = sqlite3_column_bytes(stmt, col);
    if (!txt || len <= 0) return {};
    return std::string(reinterpret_cast<const char*>(txt), static_cast<size_t>(len));
}

} // namespace

DatabaseManager::DatabaseManager() {
    const std::string appData = ds::appDataDir();
    m_projectsDir = ds::joinPath(appData, "Databases/Libraries/Projects");
    m_dbPath = ds::joinPath(appData, "Databases/Libraries/libraries.db");
    ds::createDirectories(m_projectsDir);
}

DatabaseManager::DatabaseManager(std::string customDbPath)
    : m_dbPath(std::move(customDbPath)) {
    const std::string parent = ds::parentDirOf(m_dbPath);
    m_projectsDir = ds::joinPath(parent, "Projects");
    if (!parent.empty()) ds::createDirectories(parent);
    ds::createDirectories(m_projectsDir);
}

DatabaseManager::~DatabaseManager() {
    close();
}

void DatabaseManager::close() {
    if (m_db) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

bool DatabaseManager::initialize() {
    close();
    const std::string parent = ds::parentDirOf(m_dbPath);
    if (!parent.empty()) ds::createDirectories(parent);

    const int rc = sqlite3_open_v2(
        m_dbPath.c_str(), &m_db,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
        nullptr);
    if (rc != SQLITE_OK) {
        std::fprintf(stderr, "[DatabaseManager] Failed to open %s: %s\n",
                     m_dbPath.c_str(), m_db ? sqlite3_errmsg(m_db) : "out of memory");
        close();
        return false;
    }

    return createTables();
}

bool DatabaseManager::createTables() {
    if (!m_db) return false;

    static constexpr const char* kCreateSql =
        "CREATE TABLE IF NOT EXISTS projects ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "name TEXT NOT NULL, "
        "created_at DATETIME DEFAULT CURRENT_TIMESTAMP, "
        "modified_at DATETIME DEFAULT CURRENT_TIMESTAMP, "
        "thumbnail_path TEXT, "
        "project_data TEXT"
        ");";

    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, kCreateSql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        std::fprintf(stderr, "[DatabaseManager] Failed to create projects table: %s\n",
                     errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return false;
    }
    return true;
}

std::vector<ProjectRecord> DatabaseManager::getProjects() const {
    std::vector<ProjectRecord> list;
    if (!m_db) return list;

    static constexpr const char* kSql =
        "SELECT id, name, created_at, modified_at, thumbnail_path, project_data "
        "FROM projects ORDER BY modified_at DESC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return list;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        ProjectRecord rec;
        rec.id = sqlite3_column_int(stmt, 0);
        rec.name = colText(stmt, 1);
        rec.createdAt = colText(stmt, 2);
        rec.modifiedAt = colText(stmt, 3);
        rec.thumbnailPath = colText(stmt, 4);
        rec.projectData = colText(stmt, 5);
        list.push_back(std::move(rec));
    }
    sqlite3_finalize(stmt);
    return list;
}

ProjectRecord DatabaseManager::getProject(int id) const {
    ProjectRecord rec;
    if (!m_db) return rec;

    static constexpr const char* kSql =
        "SELECT id, name, created_at, modified_at, thumbnail_path, project_data "
        "FROM projects WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return rec;
    }
    sqlite3_bind_int(stmt, 1, id);

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        rec.id = sqlite3_column_int(stmt, 0);
        rec.name = colText(stmt, 1);
        rec.createdAt = colText(stmt, 2);
        rec.modifiedAt = colText(stmt, 3);
        rec.thumbnailPath = colText(stmt, 4);
        rec.projectData = colText(stmt, 5);
    }
    sqlite3_finalize(stmt);
    return rec;
}

int DatabaseManager::addProject(std::string_view name, std::string_view thumbnailPath, std::string_view projectData) {
    if (!m_db) return -1;

    static constexpr const char* kSql =
        "INSERT INTO projects (name, created_at, modified_at, thumbnail_path, project_data) "
        "VALUES (?, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return -1;
    }

    sqlite3_bind_text(stmt, 1, name.data(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, thumbnailPath.data(), static_cast<int>(thumbnailPath.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, projectData.data(), static_cast<int>(projectData.size()), SQLITE_TRANSIENT);

    int newId = -1;
    if (sqlite3_step(stmt) == SQLITE_DONE) {
        newId = static_cast<int>(sqlite3_last_insert_rowid(m_db));
    }
    sqlite3_finalize(stmt);
    return newId;
}

bool DatabaseManager::updateProject(const ProjectRecord& record) {
    if (!m_db) return false;

    static constexpr const char* kSql =
        "UPDATE projects SET name = ?, modified_at = CURRENT_TIMESTAMP, "
        "thumbnail_path = ?, project_data = ? WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, record.name.data(), static_cast<int>(record.name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, record.thumbnailPath.data(), static_cast<int>(record.thumbnailPath.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, record.projectData.data(), static_cast<int>(record.projectData.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, record.id);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool DatabaseManager::updateProjectData(int id, std::string_view projectData) {
    if (!m_db) return false;

    static constexpr const char* kSql =
        "UPDATE projects SET project_data = ?, modified_at = CURRENT_TIMESTAMP WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }

    sqlite3_bind_text(stmt, 1, projectData.data(), static_cast<int>(projectData.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, id);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

std::string DatabaseManager::getProjectData(int id) const {
    if (!m_db) return {};

    static constexpr const char* kSql = "SELECT project_data FROM projects WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return {};
    }
    sqlite3_bind_int(stmt, 1, id);

    std::string out;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = colText(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return out;
}

void DatabaseManager::updateProjectModifiedAt(int id) {
    if (!m_db) return;

    static constexpr const char* kSql =
        "UPDATE projects SET modified_at = CURRENT_TIMESTAMP WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return;
    }
    sqlite3_bind_int(stmt, 1, id);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

bool DatabaseManager::deleteProject(int id) {
    if (!m_db) return false;

    static constexpr const char* kSql = "DELETE FROM projects WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_int(stmt, 1, id);

    const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

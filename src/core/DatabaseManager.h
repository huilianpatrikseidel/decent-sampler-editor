#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "CoreLibExport.h"

struct sqlite3;

struct ProjectRecord {
    int id = -1;
    std::string name;
    std::string createdAt;  // SQLite DATETIME string ("YYYY-MM-DD HH:MM:SS")
    std::string modifiedAt;
    std::string thumbnailPath;
    std::string projectData;
};

class CORELIB_EXPORT DatabaseManager {
public:
    DatabaseManager();
    explicit DatabaseManager(std::string customDbPath);
    ~DatabaseManager();

    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    bool initialize();
    void close();

    [[nodiscard]] std::vector<ProjectRecord> getProjects() const;
    [[nodiscard]] ProjectRecord getProject(int id) const;

    int addProject(std::string_view name, std::string_view thumbnailPath, std::string_view projectData);
    bool updateProject(const ProjectRecord& record);
    bool updateProjectData(int id, std::string_view projectData);
    [[nodiscard]] std::string getProjectData(int id) const;
    void updateProjectModifiedAt(int id);
    bool deleteProject(int id);

    [[nodiscard]] const std::string& getDatabasePath() const noexcept { return m_dbPath; }
    [[nodiscard]] const std::string& getProjectsDirectory() const noexcept { return m_projectsDir; }

private:
    bool createTables();

    sqlite3* m_db = nullptr;
    std::string m_dbPath;
    std::string m_projectsDir;
};

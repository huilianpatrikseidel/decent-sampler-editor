#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "CoreLibExport.h"

class CORELIB_EXPORT DsNode {
public:
    explicit DsNode(std::string tagName);
    virtual ~DsNode() = default;

    DsNode(const DsNode&) = delete;
    DsNode& operator=(const DsNode&) = delete;
    DsNode(DsNode&&) = delete;
    DsNode& operator=(DsNode&&) = delete;

    void setAttribute(const std::string& name, std::string value);
    void setAttribute(const std::string& name, const char* value);
    void setAttribute(const std::string& name, int value);
    void setAttribute(const std::string& name, long long value);
    void setAttribute(const std::string& name, double value);

    [[nodiscard]] std::string getAttribute(const std::string& name) const;
    [[nodiscard]] bool hasAttribute(const std::string& name) const;
    void removeAttribute(const std::string& name);

    void setText(std::string text);

    DsNode* addChild(std::unique_ptr<DsNode> child);
    DsNode* addChild(std::string tagName);

    [[nodiscard]] const std::vector<std::unique_ptr<DsNode>>& getChildren() const noexcept { return m_children; }
    [[nodiscard]] const std::string& tagName() const noexcept { return m_tagName; }

    virtual void writeXml(std::string& out, int indentLevel = 0) const;

protected:
    std::string m_tagName;
    std::string m_text;
    std::vector<std::pair<std::string, std::string>> m_attributes; // preserves insertion order (e.g. levelUnit before level)
    std::vector<std::unique_ptr<DsNode>> m_children;
};

class CORELIB_EXPORT DsDocument : public DsNode {
public:
    DsDocument();

    DsDocument(const DsDocument&) = delete;
    DsDocument& operator=(const DsDocument&) = delete;

    [[nodiscard]] std::string toXmlString() const;
    void writeXml(std::string& out, int indentLevel = 0) const override;
};

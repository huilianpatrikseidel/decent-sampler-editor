#include "DsDom.h"

#include <algorithm>

#include "common/Utf8.h"

DsNode::DsNode(std::string tagName) : m_tagName(std::move(tagName)) {}

void DsNode::setAttribute(const std::string& name, std::string value) {
    for (auto& [k, v] : m_attributes) {
        if (k == name) {
            v = std::move(value);
            return;
        }
    }
    m_attributes.emplace_back(name, std::move(value));
}

void DsNode::setAttribute(const std::string& name, const char* value) {
    setAttribute(name, value ? std::string(value) : std::string{});
}

void DsNode::setAttribute(const std::string& name, int value) {
    setAttribute(name, std::to_string(value));
}

void DsNode::setAttribute(const std::string& name, long long value) {
    setAttribute(name, std::to_string(value));
}

void DsNode::setAttribute(const std::string& name, double value) {
    setAttribute(name, ds::formatNumberCompact(value, 6));
}

std::string DsNode::getAttribute(const std::string& name) const {
    for (const auto& [k, v] : m_attributes) {
        if (k == name) return v;
    }
    return {};
}

bool DsNode::hasAttribute(const std::string& name) const {
    for (const auto& [k, v] : m_attributes) {
        (void)v;
        if (k == name) return true;
    }
    return false;
}

void DsNode::removeAttribute(const std::string& name) {
    std::erase_if(m_attributes, [&name](const auto& kv) { return kv.first == name; });
}

void DsNode::setText(std::string text) {
    m_text = std::move(text);
}

DsNode* DsNode::addChild(std::unique_ptr<DsNode> child) {
    DsNode* ptr = child.get();
    m_children.push_back(std::move(child));
    return ptr;
}

DsNode* DsNode::addChild(std::string tagName) {
    auto child = std::make_unique<DsNode>(std::move(tagName));
    DsNode* ptr = child.get();
    m_children.push_back(std::move(child));
    return ptr;
}

void DsNode::writeXml(std::string& out, int indentLevel) const {
    const std::string indent(static_cast<size_t>(indentLevel) * 2u, ' ');
    out.append(indent);
    out.push_back('<');
    out.append(m_tagName);

    for (const auto& [k, v] : m_attributes) {
        out.push_back(' ');
        out.append(k);
        out.append("=\"");
        out.append(ds::xmlEscape(v));
        out.push_back('"');
    }

    if (m_children.empty() && m_text.empty()) {
        out.append("/>\n");
        return;
    }

    out.push_back('>');
    if (!m_text.empty()) {
        out.append(ds::xmlEscape(m_text));
    }

    if (!m_children.empty()) {
        out.push_back('\n');
        for (const auto& child : m_children) {
            child->writeXml(out, indentLevel + 1);
        }
        out.append(indent);
    }

    out.append("</");
    out.append(m_tagName);
    out.append(">\n");
}

DsDocument::DsDocument() : DsNode("DecentSampler") {
    setAttribute("pluginVersion", 1);
}

std::string DsDocument::toXmlString() const {
    std::string out;
    out.reserve(4096);
    out.append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    writeXml(out, 0);
    return out;
}

void DsDocument::writeXml(std::string& out, int indentLevel) const {
    DsNode::writeXml(out, indentLevel);
}

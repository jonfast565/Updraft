#include "DomainWriter.h"

#include "updraft/vm_hosts/VmCreate.h"

#include <pugixml.hpp>

namespace updraft::vm_hosts
{

pugi::xml_node DomainWriter::with(pugi::xml_node parent, const char* name,
                                  const std::vector<std::pair<const char*, std::string>>& attributes,
                                  const std::string& text)
{
    pugi::xml_node node = parent.append_child(name);

    for (const auto& [key, value] : attributes)
    {
        node.append_attribute(key).set_value(value.c_str());
    }

    if (!text.empty())
    {
        node.text().set(text.c_str());
    }

    return node;
}

void DomainWriter::disk(pugi::xml_node devices, const std::string& file, const char* format, const char* target,
                        const char* bus, const char* order)
{
    pugi::xml_node node = with(devices, "disk", { { "type", "file" }, { "device", "disk" } });

    with(node, "driver", { { "name", "qemu" }, { "type", format } });
    with(node, "source", { { "file", file } });
    with(node, "target", { { "dev", target }, { "bus", bus } });

    if (*order)
    {
        with(node, "boot", { { "order", order } });
    }
}

void DomainWriter::network(pugi::xml_node devices, const VmCreate& c, const char* model)
{
    const std::string& net = c.network.on("libvirt");
    const bool bridge = net.starts_with("bridge:");
    pugi::xml_node node = with(devices, "interface", { { "type", bridge ? "bridge" : "user" } });

    with(node, "mac", { { "address", c.entry.mac } });

    if (bridge)
    {
        with(node, "source", { { "bridge", net.substr(7) } });
    }

    with(node, "model", { { "type", model } });
}

std::string DomainWriter::text(const pugi::xml_document& doc)
{
    // our own pugixml is built without streams
    struct Writer : pugi::xml_writer
    {
        std::string out;

        void write(const void* data, size_t size) override { out.append(static_cast<const char*>(data), size); }
    } writer;

    doc.save(writer, "  ");
    return writer.out;
}

} // namespace updraft::vm_hosts

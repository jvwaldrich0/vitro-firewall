// SPDX-License-Identifier: GPL-2.0-or-later
#include "nft.h"
#include "rules.h"

#include <cstring>
#include <jansson.h>
#include <map>
#include <memory>
#include <nftables/libnftables.h>

namespace
{
struct Context {
    nft_ctx *c = nft_ctx_new(NFT_CTX_DEFAULT);
    Context()
    {
        if (c) {
            nft_ctx_buffer_output(c);
            nft_ctx_buffer_error(c);
        }
    }
    ~Context()
    {
        if (c)
            nft_ctx_free(c);
    }
    bool run(const std::string &text) { return c && nft_run_cmd_from_buffer(c, text.c_str()) == 0; }
};

// each match of a rule: what is looked at, and the value
const json_t *match(const json_t *expression, const char *&protocol, const char *&field)
{
    const json_t *m = json_object_get(expression, "match"), *payload = json_object_get(json_object_get(m, "left"), "payload");
    protocol = json_string_value(json_object_get(payload, "protocol"));
    field = json_string_value(json_object_get(payload, "field"));
    return protocol && field ? json_object_get(m, "right") : nullptr;
}

void ports(const json_t *value, bool udp, std::vector<Nft::Ports> &out)
{
    size_t i;
    const json_t *one;
    if (json_is_integer(value)) {
        out.push_back({udp, int(json_integer_value(value)), int(json_integer_value(value))});
    } else if (const json_t *range = json_object_get(value, "range"); json_array_size(range) == 2) {
        out.push_back({udp, int(json_integer_value(json_array_get(range, 0))), int(json_integer_value(json_array_get(range, 1)))});
    } else if (const json_t *set = json_object_get(value, "set")) {
        json_array_foreach(set, i, one) ports(one, udp, out);
    }
}
}

bool Nft::run(const std::string &text, std::string *trouble)
{
    Context nft;
    if (nft.run(text))
        return true;
    if (trouble)
        *trouble = nft.c ? nft_ctx_get_error_buffer(nft.c) : "libnftables doesn't start";
    return false;
}

std::string Nft::ours()
{
    Context nft;
    return nft.run(std::string("list table inet ") + Fire::Table) ? nft_ctx_get_output_buffer(nft.c) : "";
}

Nft::Rest Nft::rest()
{
    Context nft;
    if (!nft.c)
        return {};
    nft_ctx_output_set_flags(nft.c, NFT_CTX_OUTPUT_JSON | NFT_CTX_OUTPUT_NUMERIC_PROTO);
    return nft.run("list ruleset") ? read(nft_ctx_get_output_buffer(nft.c)) : Rest();
}

Nft::Rest Nft::read(const std::string &json)
{
    Rest out;
    json_error_t error;
    const std::unique_ptr<json_t, decltype(&json_decref)> root(json_loadb(json.data(), json.size(), 0, &error), json_decref);
    const json_t *all = json_object_get(root.get(), "nftables"), *one, *expression;
    std::map<std::string, Other> tables;
    size_t i, j;
    const auto text = [](const json_t *of, const char *name) { const char *t = json_string_value(json_object_get(of, name)); return std::string(t ? t : ""); };
    json_array_foreach(all, i, one) {
        const json_t *chain = json_object_get(one, "chain");
        const std::string family = text(chain, "family"), table = text(chain, "table"), name = text(chain, "name"), hook = text(chain, "hook");
        if (table == Fire::Table || (family != "inet" && family != "ip" && family != "ip6"))
            continue;
        // ufw writes with iptables, into tables with the usual names
        const std::string who = name.starts_with("ufw-") || name.starts_with("ufw6-") ? "ufw" : table == "firewalld" ? table : family + ' ' + table;
        if (who == "ufw" || ((hook == "input" || hook == "prerouting") && text(chain, "type") == "filter" && (text(chain, "policy") == "drop" || (who == "firewalld" && hook == "input")))) {
            Other &other = tables[who];
            other.name = who;
            other.drops = true;
        }
    }
    json_array_foreach(all, i, one) {
        const json_t *rule = json_object_get(one, "rule"), *expressions = json_object_get(rule, "expr");
        if (text(rule, "table") == Fire::Table)
            continue;
        std::vector<Ports> found;
        bool forwards = false;
        json_array_foreach(expressions, j, expression) {
            const char *protocol = nullptr, *field = nullptr;
            if (const json_t *value = match(expression, protocol, field); value && !strcmp(field, "dport") && (!strcmp(protocol, "tcp") || !strcmp(protocol, "udp")))
                ports(value, !strcmp(protocol, "udp"), found);
            // written by nft itself, or by iptables
            forwards |= json_object_get(expression, "dnat") || text(json_object_get(expression, "xt"), "name") == "DNAT";
        }
        if (forwards && found.empty())
            found.push_back({});
        if (forwards)
            out.forwarded.insert(out.forwarded.end(), found.begin(), found.end());
    }
    for (const auto &[name, other] : tables)
        out.others.push_back(other);
    if (out.forwarded.size() > 500)
        out.forwarded.resize(500);
    return out;
}

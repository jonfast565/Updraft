// +--------------------------------------------------------------------------------------------------+
// | File:        ProductReader.h                                                                     |
// | Description: Writes and reads a product's state as JSON for an old client's state file.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/ProductState.h"

namespace updraft::legacy
{

class ProductReader
{
public:
    static std::optional<ProductState> read(const base::Json& o);

    static std::optional<Attempt> attempt(const base::Json& l);

    static base::Json write(const ProductState& p);

    static base::Json write(const Attempt& a)
    {
        return base::Json()
            .set("result", Attempt::name(a.result))
            .set("version", a.version.toString())
            .set("at", base::Time::toIso(a.at))
            .set("message", a.message);
    }

private:
    static bool choices(const base::Json& o, ProductState* p);

    static void writeChoices(const ProductState& p, base::Json* o);

    static bool version(const base::Json& v, std::optional<base::Version>* out);

    static bool time(const base::Json& v, std::optional<base::TimePoint>* out);
};

} // namespace updraft::legacy

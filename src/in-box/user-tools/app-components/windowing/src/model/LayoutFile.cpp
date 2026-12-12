// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Layouts as JSON. See LayoutFile.h for the format.

#include "pch.h"
#include "LayoutFile.h"

#include <cmath>
#include <limits>
#include <set>
#include <type_traits>

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;
using winrt::Windows::Data::Json::JsonValueType;

namespace docking
{
    namespace
    {
        JsonObject PlacementToJson(_In_ Placement const& p)
        {
            JsonObject o;
            o.SetNamedValue(L"x", JsonValue::CreateNumberValue(p.bounds.x));
            o.SetNamedValue(L"y", JsonValue::CreateNumberValue(p.bounds.y));
            o.SetNamedValue(L"width", JsonValue::CreateNumberValue(p.bounds.width));
            o.SetNamedValue(L"height", JsonValue::CreateNumberValue(p.bounds.height));
            o.SetNamedValue(L"monitor", JsonValue::CreateStringValue(p.monitor));
            o.SetNamedValue(L"monitorX", JsonValue::CreateNumberValue(p.monitorRect.x));
            o.SetNamedValue(L"monitorY", JsonValue::CreateNumberValue(p.monitorRect.y));
            o.SetNamedValue(L"monitorWidth", JsonValue::CreateNumberValue(p.monitorRect.width));
            o.SetNamedValue(L"monitorHeight", JsonValue::CreateNumberValue(p.monitorRect.height));
            o.SetNamedValue(L"dpi", JsonValue::CreateNumberValue(p.dpi));
            o.SetNamedValue(L"maximized", JsonValue::CreateBooleanValue(p.maximized));
            return o;
        }

        // A JSON number as a whole number of type T, truncated toward zero as a cast does.
        // Casting a number T can't hold is undefined, so those take T's nearest limit instead.
        template <typename T>
        T WholeNumber(_In_ double value)
        {
            static_assert(std::is_integral_v<T>);
            using Limits = std::numeric_limits<T>;

            if (std::isnan(value))
            {
                return T{};
            }

            if (value >= std::ldexp(1.0, Limits::digits))
            {
                return (Limits::max)();
            }

            if (value <= static_cast<double>((Limits::min)()) - 1.0)
            {
                return (Limits::min)();
            }

            return static_cast<T>(value);
        }

        // What Windows.Data.Json reports for a value of the wrong type, a missing value, or a
        // number it can't read.
        bool IsJsonValueError(_In_ winrt::hresult code) noexcept
        {
            HRESULT const hr = code;
            return hr == E_ILLEGAL_METHOD_CALL || hr == WEB_E_JSON_VALUE_NOT_FOUND || hr == WEB_E_INVALID_JSON_NUMBER;
        }

        int32_t Int(_In_ JsonObject const& o, _In_ wchar_t const* name, _In_ int32_t fallback = 0)
        {
            return WholeNumber<int32_t>(o.GetNamedNumber(name, fallback));
        }

        Placement PlacementFromJson(_In_ JsonObject const& o)
        {
            Placement p;
            p.bounds = Rect{ Int(o, L"x"), Int(o, L"y"), Int(o, L"width"), Int(o, L"height") };
            p.monitor = o.GetNamedString(L"monitor", L"").c_str();
            p.monitorRect = Rect{ Int(o, L"monitorX"), Int(o, L"monitorY"), Int(o, L"monitorWidth"), Int(o, L"monitorHeight") };
            p.dpi = static_cast<uint32_t>(std::max(48, Int(o, L"dpi", 96)));
            p.maximized = o.GetNamedBoolean(L"maximized", false);
            return p;
        }

        bool ClosedPlacementIsValid(_In_ JsonObject const& o)
        {
            for (auto key : { L"x", L"y", L"width", L"height", L"monitorX", L"monitorY", L"monitorWidth", L"monitorHeight", L"dpi" })
            {
                if (!o.HasKey(key)) { continue; }
                auto value = o.GetNamedValue(key);
                if (value.ValueType() != JsonValueType::Number) { return false; }
                auto const number = value.GetNumber();
                if (!std::isfinite(number) || std::floor(number) != number ||
                    number < (std::numeric_limits<int32_t>::min)() || number > (std::numeric_limits<int32_t>::max)())
                {
                    return false;
                }
            }
            return (!o.HasKey(L"monitor") || o.GetNamedValue(L"monitor").ValueType() == JsonValueType::String) &&
                (!o.HasKey(L"maximized") || o.GetNamedValue(L"maximized").ValueType() == JsonValueType::Boolean);
        }

        wchar_t const* SideName(_In_ Side side)
        {
            switch (side)
            {
            case Side::Left: return L"left";
            case Side::Top: return L"top";
            case Side::Right: return L"right";
            case Side::Bottom: return L"bottom";
            default: return L"center";
            }
        }

        std::optional<Side> SideFrom(_In_ std::wstring const& name)
        {
            for (auto side : { Side::Left, Side::Top, Side::Right, Side::Bottom, Side::Center })
            {
                if (name == SideName(side))
                {
                    return side;
                }
            }

            return std::nullopt;
        }

        JsonObject NodeToJson(_In_ Node const& node)
        {
            JsonObject o;

            if (node.isGroup)
            {
                JsonArray tabs;

                for (auto const& pane : node.panes)
                {
                    tabs.Append(JsonValue::CreateStringValue(pane));
                }

                o.SetNamedValue(L"tabs", tabs);
                o.SetNamedValue(L"active", JsonValue::CreateNumberValue(static_cast<double>(node.active)));
                return o;
            }

            JsonArray children;
            JsonArray weights;

            for (size_t i = 0; i < node.children.size(); i++)
            {
                children.Append(NodeToJson(*node.children[i]));
                weights.Append(JsonValue::CreateNumberValue(node.weights[i]));
            }

            o.SetNamedValue(L"split", JsonValue::CreateStringValue(node.orientation == Orientation::Horizontal ? L"horizontal" : L"vertical"));
            o.SetNamedValue(L"weights", weights);
            o.SetNamedValue(L"children", children);
            return o;
        }

        std::unique_ptr<Node> NodeFromJson(_In_ JsonObject const& o, _Inout_ std::wstring& error, _In_ int depth)
        {
            if (depth > 64)
            {
                error = L"the layout is nested too deeply";
                return nullptr;
            }

            if (o.HasKey(L"tabs"))
            {
                std::vector<PaneId> panes;

                for (auto const& v : o.GetNamedArray(L"tabs"))
                {
                    if (v.ValueType() != JsonValueType::String || v.GetString().empty())
                    {
                        error = L"a tab isn't a pane name";
                        return nullptr;
                    }

                    panes.emplace_back(v.GetString().c_str());
                }

                auto active = WholeNumber<size_t>(std::max(0.0, o.GetNamedNumber(L"active", 0)));
                return Layout::MakeGroup(std::move(panes), active);
            }

            if (o.HasKey(L"split"))
            {
                std::wstring dir = o.GetNamedString(L"split").c_str();

                if (dir != L"horizontal" && dir != L"vertical")
                {
                    error = L"a split is neither horizontal nor vertical";
                    return nullptr;
                }

                std::vector<std::unique_ptr<Node>> children;
                std::vector<double> weights;

                for (auto const& v : o.GetNamedArray(L"children", JsonArray{}))
                {
                    if (v.ValueType() != JsonValueType::Object)
                    {
                        error = L"a split's child isn't an object";
                        return nullptr;
                    }

                    auto child = NodeFromJson(v.GetObject(), error, depth + 1);

                    if (!child)
                    {
                        return nullptr;
                    }

                    children.push_back(std::move(child));
                }

                for (auto const& v : o.GetNamedArray(L"weights", JsonArray{}))
                {
                    weights.push_back(v.ValueType() == JsonValueType::Number ? v.GetNumber() : 1.0);
                }

                weights.resize(children.size(), 1.0);

                for (auto& w : weights)
                {
                    if (!(w > 0))
                    {
                        w = 1.0;
                    }
                }

                return Layout::MakeSplit(dir == L"horizontal" ? Orientation::Horizontal : Orientation::Vertical, std::move(children), std::move(weights));
            }

            error = L"a node is neither tabs nor a split";
            return nullptr;
        }
    }

    _Use_decl_annotations_
    std::wstring ToJson(Layout const& layout, int order)
    {
        JsonObject o;
        o.SetNamedValue(L"format", JsonValue::CreateNumberValue(LayoutFormat));
        o.SetNamedValue(L"name", JsonValue::CreateStringValue(layout.name));

        if (order != 0)
        {
            o.SetNamedValue(L"order", JsonValue::CreateNumberValue(order));
        }

        JsonArray windows;
        if (!layout.moveUnits.empty())
        {
            JsonArray units;
            for (auto const& [owner, members] : layout.moveUnits)
            {
                JsonObject unit;
                unit.SetNamedValue(L"owner", JsonValue::CreateStringValue(owner));
                JsonArray panes;
                for (auto const& pane : members) { panes.Append(JsonValue::CreateStringValue(pane)); }
                unit.SetNamedValue(L"members", panes);
                units.Append(unit);
            }
            o.SetNamedValue(L"moveUnits", units);
        }
        if (!layout.showSingleTab.empty())
        {
            JsonArray panes;
            for (auto const& pane : layout.showSingleTab) { panes.Append(JsonValue::CreateStringValue(pane)); }
            o.SetNamedValue(L"showSingleTab", panes);
        }
        if (!layout.lastFloating.empty())
        {
            JsonArray remembered;
            for (auto const& [pane, placement] : layout.lastFloating)
            {
                JsonObject item;
                item.SetNamedValue(L"pane", JsonValue::CreateStringValue(pane));
                item.SetNamedValue(L"placement", PlacementToJson(placement));
                remembered.Append(item);
            }
            o.SetNamedValue(L"lastFloating", remembered);
        }

        for (auto const& w : layout.Windows())
        {
            JsonObject jw;
            jw.SetNamedValue(L"main", JsonValue::CreateBooleanValue(w->isMain));
            jw.SetNamedValue(L"name", JsonValue::CreateStringValue(w->name));
            jw.SetNamedValue(L"pinned", JsonValue::CreateBooleanValue(w->pinned));
            jw.SetNamedValue(L"filled", JsonValue::CreateStringValue(w->filled));
            jw.SetNamedValue(L"placement", PlacementToJson(w->placement));

            if (w->root)
            {
                jw.SetNamedValue(L"root", NodeToJson(*w->root));
            }

            if (!w->collapsed.empty())
            {
                JsonArray collapsed;

                for (auto const& c : w->collapsed)
                {
                    JsonObject jc = NodeToJson(*c.group);
                    JsonArray beside;

                    for (auto const& pane : c.beside)
                    {
                        beside.Append(JsonValue::CreateStringValue(pane));
                    }

                    jc.SetNamedValue(L"edge", JsonValue::CreateStringValue(SideName(c.edge)));
                    jc.SetNamedValue(L"size", JsonValue::CreateNumberValue(c.size));
                    jc.SetNamedValue(L"beside", beside);
                    jc.SetNamedValue(L"side", JsonValue::CreateStringValue(SideName(c.side)));
                    jc.SetNamedValue(L"share", JsonValue::CreateNumberValue(c.share));
                    collapsed.Append(jc);
                }

                jw.SetNamedValue(L"collapsed", collapsed);
            }

            windows.Append(jw);
        }

        o.SetNamedValue(L"windows", windows);
        if (!layout.closedHints.empty())
        {
            std::map<WindowId, uint32_t> references{ { NoWindow, 0 } };
            for (auto const& window : layout.Windows())
            {
                references.emplace(window->id, static_cast<uint32_t>(references.size()));
            }
            JsonArray closed;
            for (auto const& [pane, hint] : layout.closedHints)
            {
                if (layout.Contains(pane)) { continue; }
                auto const reference = references.emplace(hint.window, static_cast<uint32_t>(references.size())).first;
                JsonObject item;
                item.SetNamedValue(L"pane", JsonValue::CreateStringValue(pane));
                item.SetNamedValue(L"window", JsonValue::CreateNumberValue(reference->second));
                item.SetNamedValue(L"nextTo", JsonValue::CreateStringValue(hint.nextTo));
                item.SetNamedValue(L"side", JsonValue::CreateStringValue(SideName(hint.side)));
                if (hint.floating)
                {
                    JsonObject floating;
                    floating.SetNamedValue(L"name", JsonValue::CreateStringValue(hint.floating->name));
                    floating.SetNamedValue(L"pinned", JsonValue::CreateBooleanValue(hint.floating->pinned));
                    floating.SetNamedValue(L"placement", PlacementToJson(hint.floating->placement));
                    item.SetNamedValue(L"floating", floating);
                }
                closed.Append(item);
            }
            if (closed.Size()) { o.SetNamedValue(L"closed", closed); }
        }
        JsonArray outside;

        for (auto const& ow : layout.outside)
        {
            JsonObject jo;
            jo.SetNamedValue(L"id", JsonValue::CreateStringValue(ow.id));
            jo.SetNamedValue(L"pinned", JsonValue::CreateBooleanValue(ow.pinned));
            jo.SetNamedValue(L"open", JsonValue::CreateBooleanValue(ow.open));
            jo.SetNamedValue(L"placement", PlacementToJson(ow.placement));
            outside.Append(jo);
        }

        o.SetNamedValue(L"outside", outside);
        return std::wstring(o.Stringify());
    }

    // FromJson without its handling of wrong-typed values.
    static std::optional<Layout> ReadLayout(_In_ std::wstring_view json, _Out_opt_ std::wstring* error, _Out_opt_ int* order)
    {
        std::wstring why;
        auto fail = [&](std::wstring message) -> std::optional<Layout>
        {
            if (error)
            {
                *error = std::move(message);
            }

            return std::nullopt;
        };

        JsonObject o{ nullptr };

        if (!JsonObject::TryParse(winrt::hstring(json), o))
        {
            return fail(L"the file isn't JSON");
        }

        int format = WholeNumber<int>(o.GetNamedNumber(L"format", 0));

        if (format < 1 || format > LayoutFormat)
        {
            return fail(L"the file is a layout format this version doesn't know");
        }

        Layout layout;
        layout.name = o.GetNamedString(L"name", L"").c_str();
        if (o.HasKey(L"showSingleTab"))
        {
            for (auto const& value : o.GetNamedArray(L"showSingleTab"))
            {
                if (value.ValueType() != JsonValueType::String || value.GetString().empty())
                {
                    return fail(L"a single tab preference has no pane name");
                }
                layout.showSingleTab.emplace(value.GetString());
            }
        }

        if (order)
        {
            *order = WholeNumber<int>(o.GetNamedNumber(L"order", 0));
        }

        bool sawMain = false;
        std::map<uint32_t, WindowId> references{ { 0, NoWindow } };
        uint32_t windowReference = 0;

        for (auto const& v : o.GetNamedArray(L"windows", JsonArray{}))
        {
            if (v.ValueType() != JsonValueType::Object)
            {
                return fail(L"a window isn't an object");
            }

            auto jw = v.GetObject();
            std::unique_ptr<Node> root;

            if (jw.HasKey(L"root"))
            {
                root = NodeFromJson(jw.GetNamedObject(L"root"), why, 0);

                if (!root)
                {
                    return fail(why);
                }
            }

            Placement placement = jw.HasKey(L"placement") ? PlacementFromJson(jw.GetNamedObject(L"placement")) : Placement{};
            WindowId id = NoWindow;

            if (jw.GetNamedBoolean(L"main", false) && !sawMain)
            {
                sawMain = true;
                layout.SetMainRoot(std::move(root));
                id = layout.MainWindow()->id;
                layout.SetPlacement(id, placement);
                layout.SetName(id, jw.GetNamedString(L"name", L"").c_str());
            }
            else
            {
                id = layout.AddFloatingWindow(std::move(root), placement, jw.GetNamedString(L"name", L"").c_str());
            }
            references.emplace(++windowReference, id);

            if (id != NoWindow)
            {
                for (auto const& cv : jw.GetNamedArray(L"collapsed", JsonArray{}))
                {
                    if (cv.ValueType() != JsonValueType::Object)
                    {
                        return fail(L"a collapsed group isn't an object");
                    }

                    auto jc = cv.GetObject();

                    if (!jc.HasKey(L"tabs"))
                    {
                        return fail(L"a collapsed group has no tabs");
                    }

                    CollapsedGroup c;
                    c.group = NodeFromJson(jc, why, 0);

                    if (!c.group)
                    {
                        return fail(why);
                    }

                    auto edge = SideFrom(jc.GetNamedString(L"edge", L"left").c_str());

                    if (!edge || *edge == Side::Center)
                    {
                        return fail(L"a collapsed group's edge isn't left, top, right, or bottom");
                    }

                    c.edge = *edge;
                    c.size = std::max(0.0, jc.GetNamedNumber(L"size", 0));
                    c.side = SideFrom(jc.GetNamedString(L"side", L"").c_str()).value_or(c.edge);
                    c.share = std::clamp(jc.GetNamedNumber(L"share", 0), 0.0, 1.0);

                    for (auto const& b : jc.GetNamedArray(L"beside", JsonArray{}))
                    {
                        if (b.ValueType() == JsonValueType::String)
                        {
                            c.beside.emplace_back(b.GetString().c_str());
                        }
                    }

                    layout.AddCollapsed(id, std::move(c));
                }

                layout.SetPinned(id, jw.GetNamedBoolean(L"pinned", false));
                std::wstring filled = jw.GetNamedString(L"filled", L"").c_str();

                if (!filled.empty())
                {
                    layout.Fill(filled);
                }
            }
        }

        for (auto const& v : o.GetNamedArray(L"outside", JsonArray{}))
        {
            if (v.ValueType() != JsonValueType::Object)
            {
                continue;
            }

            auto jo = v.GetObject();
            OutsideWindow ow;
            ow.id = jo.GetNamedString(L"id", L"").c_str();
            ow.pinned = jo.GetNamedBoolean(L"pinned", false);
            ow.open = jo.GetNamedBoolean(L"open", false);

            if (jo.HasKey(L"placement"))
            {
                ow.placement = PlacementFromJson(jo.GetNamedObject(L"placement"));
            }

            if (!ow.id.empty())
            {
                layout.outside.push_back(std::move(ow));
            }
        }

        // A pane named twice keeps its first place.
        auto all = layout.AllPanes();
        std::vector<PaneId> unique;
        std::set<PaneId> seen;

        for (auto const& p : all)
        {
            if (seen.insert(p).second)
            {
                unique.push_back(p);
            }
        }

        if (unique.size() != all.size())
        {
            layout.Reconcile(unique);
        }

        if (o.HasKey(L"closed"))
        {
            if (o.GetNamedValue(L"closed").ValueType() != JsonValueType::Array)
            {
                return fail(L"closed panes aren't an array");
            }
            auto const closed = o.GetNamedArray(L"closed");
            WindowId nextWindow = layout.MainWindow()->id + 1;
            for (auto const& window : layout.Windows()) { nextWindow = std::max(nextWindow, window->id + 1); }
            std::set<PaneId> closedPanes;
            for (auto const& value : closed)
            {
                if (value.ValueType() != JsonValueType::Object) { return fail(L"a closed pane isn't an object"); }
                auto const item = value.GetObject();
                if (!item.HasKey(L"pane") || item.GetNamedValue(L"pane").ValueType() != JsonValueType::String ||
                    !item.HasKey(L"window") || item.GetNamedValue(L"window").ValueType() != JsonValueType::Number ||
                    (item.HasKey(L"nextTo") && item.GetNamedValue(L"nextTo").ValueType() != JsonValueType::String) ||
                    (item.HasKey(L"side") && item.GetNamedValue(L"side").ValueType() != JsonValueType::String))
                {
                    return fail(L"a closed pane's reference is invalid");
                }
                PaneId pane{ item.GetNamedString(L"pane") };
                auto const number = item.GetNamedNumber(L"window");
                auto const side = SideFrom(item.GetNamedString(L"side", L"center").c_str());
                if (pane.empty() || !closedPanes.insert(pane).second || !side ||
                    !std::isfinite(number) || std::floor(number) != number || number < 0 ||
                    number >= (std::numeric_limits<WindowId>::max)() ||
                    number > static_cast<double>(windowReference) + closed.Size())
                {
                    return fail(L"a closed pane's reference is invalid");
                }
                auto const reference = static_cast<uint32_t>(number);
                auto found = references.find(reference);
                if (found == references.end())
                {
                    found = references.emplace(reference, nextWindow++).first;
                }
                ClosedHint hint;
                hint.window = found->second;
                hint.nextTo = item.GetNamedString(L"nextTo", L"").c_str();
                hint.side = *side;
                if (item.HasKey(L"floating"))
                {
                    if (item.GetNamedValue(L"floating").ValueType() != JsonValueType::Object)
                    {
                        return fail(L"a closed pane's floating window isn't an object");
                    }
                    auto const floating = item.GetNamedObject(L"floating");
                    if (!floating.HasKey(L"placement") || floating.GetNamedValue(L"placement").ValueType() != JsonValueType::Object ||
                        (floating.HasKey(L"name") && floating.GetNamedValue(L"name").ValueType() != JsonValueType::String) ||
                        (floating.HasKey(L"pinned") && floating.GetNamedValue(L"pinned").ValueType() != JsonValueType::Boolean) ||
                        !ClosedPlacementIsValid(floating.GetNamedObject(L"placement")))
                    {
                        return fail(L"a closed pane's floating window is invalid");
                    }
                    hint.floating = ClosedFloatingWindow{
                        PlacementFromJson(floating.GetNamedObject(L"placement")),
                        std::wstring{ floating.GetNamedString(L"name", L"") },
                        floating.GetNamedBoolean(L"pinned", false) };
                }
                if (!layout.Contains(pane)) { layout.SetClosedHint(pane, hint); }
            }
        }

        if (o.HasKey(L"moveUnits"))
        {
            for (auto const& value : o.GetNamedArray(L"moveUnits"))
            {
                if (value.ValueType() != JsonValueType::Object) { return fail(L"a move unit isn't an object"); }
                auto const unit = value.GetObject();
                PaneId const owner{ unit.GetNamedString(L"owner") };
                auto [entry, added] = layout.moveUnits.try_emplace(owner);
                if (!added || owner.empty()) { return fail(L"a move unit owner is empty or repeated"); }
                for (auto const& member : unit.GetNamedArray(L"members"))
                {
                    if (member.ValueType() != JsonValueType::String || member.GetString().empty() ||
                        !entry->second.emplace(member.GetString()).second)
                    {
                        return fail(L"a move unit member is invalid or repeated");
                    }
                }
            }
            if (!layout.MoveUnitsAreValid(&why)) { return fail(why); }
        }

        if (o.HasKey(L"lastFloating"))
        {
            if (o.GetNamedValue(L"lastFloating").ValueType() != JsonValueType::Array)
            {
                return fail(L"the panes' last floating windows aren't an array");
            }
            for (auto const& value : o.GetNamedArray(L"lastFloating"))
            {
                if (value.ValueType() != JsonValueType::Object) { return fail(L"a pane's last floating window is invalid"); }
                auto const item = value.GetObject();
                if (!item.HasKey(L"pane") || item.GetNamedValue(L"pane").ValueType() != JsonValueType::String ||
                    !item.HasKey(L"placement") || item.GetNamedValue(L"placement").ValueType() != JsonValueType::Object ||
                    !ClosedPlacementIsValid(item.GetNamedObject(L"placement")))
                {
                    return fail(L"a pane's last floating window is invalid");
                }
                PaneId pane{ item.GetNamedString(L"pane") };
                if (pane.empty() || !layout.lastFloating.emplace(pane, PlacementFromJson(item.GetNamedObject(L"placement"))).second)
                {
                    return fail(L"a pane's last floating window is invalid");
                }
            }
        }
        return layout;
    }

    _Use_decl_annotations_
    std::optional<Layout> FromJson(std::wstring_view json, std::wstring* error, int* order)
    {
        try
        {
            return ReadLayout(json, error, order);
        }
        catch (winrt::hresult_error const& e)
        {
            // Only a damaged file is refused here; anything else is still the caller's to handle.
            if (!IsJsonValueError(e.code()))
            {
                throw;
            }

            if (error)
            {
                *error = L"a value in the file has the wrong type";
            }

            return std::nullopt;
        }
    }
}

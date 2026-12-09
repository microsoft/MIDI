// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Layouts as JSON. See LayoutFile.h for the format.

#include "pch.h"
#include "LayoutFile.h"

#include <set>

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

        int32_t Int(_In_ JsonObject const& o, _In_ wchar_t const* name, _In_ int32_t fallback = 0)
        {
            return static_cast<int32_t>(o.GetNamedNumber(name, fallback));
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

                auto active = static_cast<size_t>(std::max(0.0, o.GetNamedNumber(L"active", 0)));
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

    _Use_decl_annotations_
    std::optional<Layout> FromJson(std::wstring_view json, std::wstring* error, int* order)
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

        int format = static_cast<int>(o.GetNamedNumber(L"format", 0));

        if (format < 1 || format > LayoutFormat)
        {
            return fail(L"the file is a layout format this version doesn't know");
        }

        Layout layout;
        layout.name = o.GetNamedString(L"name", L"").c_str();

        if (order)
        {
            *order = static_cast<int>(o.GetNamedNumber(L"order", 0));
        }

        bool sawMain = false;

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

        return layout;
    }
}

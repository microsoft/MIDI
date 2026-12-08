// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <optional>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "MidiCiPropertyEditor.h"
#include "MidiAppJson.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp::ci
{
    namespace
    {
        EditCell CellFor(json::IJsonValue const& value)
        {
            EditCell cell{};

            switch (value.ValueType())
            {
            case json::JsonValueType::String:
                cell.Kind = EditCellKind::String;
                cell.Text = value.GetString();
                break;

            case json::JsonValueType::Number:
                cell.Kind = EditCellKind::Number;
                cell.Text = value.Stringify();
                break;

            case json::JsonValueType::Boolean:
                cell.Kind = EditCellKind::Boolean;
                cell.Text = value.GetBoolean() ? L"true" : L"false";
                break;

            default:
                // null, arrays and objects stay as JSON
                cell.Kind = EditCellKind::Json;
                cell.Text = value.Stringify();
                break;
            }

            return cell;
        }

        size_t ColumnFor(PropertyEditModel& model, std::wstring const& path)
        {
            for (size_t i = 0; i < model.Columns.size(); i++)
            {
                if (model.Columns[i].Path == path)
                {
                    return i;
                }
            }

            model.Columns.push_back(EditColumn{ path, {}, {} });

            for (auto& row : model.Rows)
            {
                row.resize(model.Columns.size());
            }

            return model.Columns.size() - 1;
        }

        void AddObject(PropertyEditModel& model, json::JsonObject const& object)
        {
            model.Rows.emplace_back(model.Columns.size());

            for (auto const& pair : object)
            {
                auto const column = ColumnFor(model, std::wstring{ pair.Key() });
                model.Rows.back()[column] = CellFor(pair.Value());
            }
        }

        std::optional<double> ReadNumber(std::wstring const& text)
        {
            if (text.empty())
            {
                return std::nullopt;
            }

            wchar_t* end{ nullptr };
            auto const value = std::wcstod(text.c_str(), &end);

            if (end == nullptr || *end != L'\0' || !std::isfinite(value))
            {
                return std::nullopt;
            }

            return value;
        }

        json::IJsonValue ValueFor(EditCell const& cell)
        {
            switch (cell.Kind)
            {
            case EditCellKind::String:
                return json::JsonValue::CreateStringValue(cell.Text);

            case EditCellKind::Number:
                if (auto const number = ReadNumber(cell.Text))
                {
                    return json::JsonValue::CreateNumberValue(*number);
                }
                break;

            case EditCellKind::Boolean:
                if (cell.Text == L"true" || cell.Text == L"false")
                {
                    return json::JsonValue::CreateBooleanValue(cell.Text == L"true");
                }
                break;

            case EditCellKind::Json:
            {
                json::JsonValue parsed{ nullptr };

                if (midiapp::TryParseJsonValue(cell.Text, parsed))
                {
                    return parsed;
                }
                break;
            }

            default:
            {
                // typed into a key that wasn't there: whatever it looks like
                if (cell.Text == L"true" || cell.Text == L"false")
                {
                    return json::JsonValue::CreateBooleanValue(cell.Text == L"true");
                }

                if (auto const number = ReadNumber(cell.Text))
                {
                    return json::JsonValue::CreateNumberValue(*number);
                }

                json::JsonValue parsed{ nullptr };

                if ((cell.Text.starts_with(L"[") || cell.Text.starts_with(L"{")) && midiapp::TryParseJsonValue(cell.Text, parsed))
                {
                    return parsed;
                }
                break;
            }
            }

            return json::JsonValue::CreateStringValue(cell.Text);
        }

        json::JsonObject ObjectFor(PropertyEditModel const& model, std::vector<EditCell> const& row)
        {
            json::JsonObject object{};

            for (size_t i = 0; i < model.Columns.size() && i < row.size(); i++)
            {
                auto const& cell = row[i];

                if (cell.Text.empty() && cell.Kind != EditCellKind::String)
                {
                    continue;
                }

                object.Insert(model.Columns[i].Path, ValueFor(cell));
            }

            return object;
        }
    }

    _Use_decl_annotations_
    bool MakePropertyEditModel(ResourceDefinition const* definition, json::IJsonValue const& body, PropertyEditModel& model) noexcept
    {
        model = PropertyEditModel{};

        try
        {
            // the catalog's columns come first, in its order
            if (definition != nullptr)
            {
                for (auto const& column : definition->Columns)
                {
                    model.Columns.push_back(EditColumn{ column.Path, column.Title, column.TitleResource });
                }

                model.IsTable = definition->View == ResourceView::Table;
            }

            if (body == nullptr)
            {
                if (!model.IsTable)
                {
                    model.Rows.emplace_back(model.Columns.size());
                }

                return true;
            }

            if (body.ValueType() == json::JsonValueType::Object)
            {
                model.IsTable = false;
                AddObject(model, body.GetObject());
                return true;
            }

            if (body.ValueType() == json::JsonValueType::Array)
            {
                model.IsTable = true;

                for (auto const& item : body.GetArray())
                {
                    if (item.ValueType() != json::JsonValueType::Object)
                    {
                        model = PropertyEditModel{};
                        return false;
                    }

                    AddObject(model, item.GetObject());
                }

                return true;
            }
        }
        catch (...)
        {
        }

        model = PropertyEditModel{};
        return false;
    }

    _Use_decl_annotations_
    void AddPropertyEditRow(PropertyEditModel& model)
    {
        model.Rows.emplace_back(model.Columns.size());
    }

    _Use_decl_annotations_
    std::wstring PropertyEditModelJson(PropertyEditModel const& model)
    {
        if (!model.IsTable)
        {
            return std::wstring{ ObjectFor(model, model.Rows.empty() ? std::vector<EditCell>{} : model.Rows.front()).Stringify() };
        }

        json::JsonArray array{};

        for (auto const& row : model.Rows)
        {
            array.Append(ObjectFor(model, row));
        }

        return std::wstring{ array.Stringify() };
    }
}

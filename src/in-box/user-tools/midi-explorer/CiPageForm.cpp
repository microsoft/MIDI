// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiPage.h"
#include "CiPageParts.h"
#include "MidiCiPropertyBody.h"
#include "MidiCiPropertyEditor.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midiexplorer::resources;

namespace midiexplorer
{
    struct CiPage::Form
    {
        // null for a custom message, which has no catalog entry
        ci::MessageDefinition const* Message{ nullptr };

        controls::ComboBox To{ nullptr };
        controls::ComboBox DeviceId{ nullptr };
        controls::ComboBox Version{ nullptr };

        enum class Input : uint8_t
        {
            Number,
            Choice,
            Flags,
            Hex,
            Text,
        };

        struct Field
        {
            ci::FieldDefinition const* Definition{ nullptr };
            Input Kind{ Input::Number };
            controls::NumberBox Number{ nullptr };
            controls::ComboBox Choice{ nullptr };
            std::vector<std::pair<controls::CheckBox, uint32_t>> Flags{};
            controls::TextBox Text{ nullptr };
        };

        std::vector<Field> Fields{};

        // Property Exchange
        bool IsPropertyExchange{ false };
        uint8_t RequestId{ 0 };
        controls::TextBlock RequestIdText{ nullptr };
        controls::NumberBox RequestIdBox{ nullptr };
        controls::ComboBox Resource{ nullptr };
        controls::TextBox ResId{ nullptr };
        controls::NumberBox Offset{ nullptr };
        controls::NumberBox Limit{ nullptr };
        controls::ComboBox Command{ nullptr };
        controls::CheckBox EditHeader{ nullptr };
        controls::TextBox Header{ nullptr };
        controls::TextBox Body{ nullptr };

        // a Set request's body as fields
        controls::StackPanel BodyFields{ nullptr };
        controls::TextBlock BodySource{ nullptr };
        ci::PropertyEditModel Model{};
        bool HasModel{ false };
        bool ShowFields{ true };
        bool ModeChosen{ false };

        // what was filled in, so a body the customer changed isn't replaced
        std::wstring PrefilledBody{};

        // a custom message
        controls::TextBox SubId2{ nullptr };
        controls::TextBox Data{ nullptr };

        controls::TextBlock Preview{ nullptr };
        controls::TextBlock Problem{ nullptr };
        controls::Button Send{ nullptr };
        controls::Button Edit{ nullptr };

        std::vector<std::vector<uint8_t>> LastPayloads{};
    };

    namespace
    {
        controls::StackPanel Labeled(winrt::hstring const& label, xaml::UIElement const& control, winrt::hstring const& help = {})
        {
            controls::StackPanel panel{};
            panel.Spacing(4);
            auto const caption = MakeLabel(label, 12, L"TextFillColorSecondaryBrush");
            panel.Children().Append(caption);
            panel.Children().Append(control);

            // the label is a separate TextBlock, so a screen reader needs to be told it names the control
            if (xaml::Automation::AutomationProperties::GetName(control).empty())
            {
                xaml::Automation::AutomationProperties::SetName(control, label);
            }

            if (!help.empty())
            {
                auto const helpText = MakeLabel(help, 11, L"TextFillColorTertiaryBrush");
                panel.Children().Append(helpText);
                xaml::Automation::AutomationProperties::SetHelpText(control, help);
            }

            return panel;
        }

        controls::ComboBoxItem Choice(winrt::hstring const& text, foundation::IInspectable const& tag)
        {
            controls::ComboBoxItem item{};
            item.Content(winrt::box_value(text));
            item.Tag(tag);
            return item;
        }

        std::optional<uint32_t> TagNumber(controls::ComboBox const& box)
        {
            if (box == nullptr)
            {
                return std::nullopt;
            }

            if (auto const item = box.SelectedItem().try_as<controls::ComboBoxItem>())
            {
                return winrt::unbox_value_or<uint32_t>(item.Tag(), 0);
            }

            return std::nullopt;
        }
    }

    uint8_t CiPage::NextRequestId() noexcept
    {
        auto const id = m_nextRequestId;
        m_nextRequestId = static_cast<uint8_t>((m_nextRequestId + 1) & 0x7F);
        return id;
    }

    _Use_decl_annotations_
    void CiPage::SetFormRequestId(uint8_t requestId) noexcept
    {
        try
        {
            if (!m_form)
            {
                return;
            }

            m_form->RequestId = requestId;

            if (m_form->RequestIdBox != nullptr)
            {
                // ValueChanged would set the next ID back to this one, which is what it already is
                m_form->RequestIdBox.Value(requestId);
            }

            UpdateFormPreview();
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to show the request ID.")
    }

    // ------------------------------------------------------------------------------ Set bodies

    _Use_decl_annotations_
    std::wstring CiPage::LastGetReplyBody(uint32_t muid, std::wstring const& resource, std::wstring const& resId, uint32_t& rowNumber) const
    {
        rowNumber = 0;

        if (resource.empty())
        {
            return {};
        }

        auto const& rows = m_conversation->Rows();

        for (auto row = rows.rbegin(); row != rows.rend(); ++row)
        {
            auto const first = m_conversation->FirstMessage(*row);

            if (first == nullptr || first->Decoded.Definition == nullptr || first->Decoded.Definition->Id != L"PropertyGetDataInquiryReply"
                || row->State != ci::RowState::Done || row->Answers == 0 || first->Decoded.SourceMuid != muid)
            {
                continue;
            }

            auto const request = m_conversation->Row(row->Answers);
            auto const requestHeader = request == nullptr ? nullptr : m_conversation->Header(*request);
            auto const replyHeader = m_conversation->Header(*row);

            if (JsonString(requestHeader, L"resource") != resource || JsonString(requestHeader, L"resId") != resId || JsonNumber(replyHeader, L"status", 200) != 200)
            {
                continue;
            }

            auto const body = ci::DecodePropertyBody(replyHeader, m_conversation->JoinedBody(*row));

            if (body.Json != nullptr)
            {
                rowNumber = row->Number;
                return body.Text;
            }
        }

        return {};
    }

    void CiPage::PrefillSetBody() noexcept
    {
        try
        {
            if (!m_form || m_form->Body == nullptr)
            {
                return;
            }

            auto& form = *m_form;
            auto const resource = std::wstring{ form.Resource.Text() };
            auto const resId = std::wstring{ form.ResId.Text() };
            auto const to = TagNumber(form.To);

            // a body the customer wrote stays
            auto const current = std::wstring{ form.Body.Text() };

            if (!current.empty() && current != form.PrefilledBody)
            {
                return;
            }

            uint32_t row{ 0 };
            auto const body = to.has_value() ? LastGetReplyBody(*to, resource, resId, row) : std::wstring{};

            form.PrefilledBody = body;
            form.Body.Text(winrt::hstring{ body });

            form.BodySource.Text(row != 0 ? res::FormatString(L"CiFormBodyFromRowFormat", static_cast<int32_t>(row))
                : resource.empty() ? winrt::hstring{} : res::GetString(L"CiFormBodyNoGet"));

            // fields when the body or the catalog gives them, unless the customer chose
            json::JsonValue parsed{ nullptr };
            bool const parses = !body.empty() && json::JsonValue::TryParse(winrt::hstring{ body }, parsed);
            ci::PropertyEditModel model{};
            bool const fits = ci::MakePropertyEditModel(m_catalog.FindResource(resource), parses ? parsed : nullptr, model) && !model.Columns.empty();

            ShowBodyAs(form.ModeChosen ? form.ShowFields : fits);
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to fill in the body.")
    }

    _Use_decl_annotations_
    void CiPage::ShowBodyAs(bool fields) noexcept
    {
        try
        {
            if (!m_form || m_form->Body == nullptr)
            {
                return;
            }

            auto& form = *m_form;
            form.ShowFields = fields;

            if (fields)
            {
                // read what the JSON says now; an empty body starts from the catalog's columns
                auto const text = std::wstring{ form.Body.Text() };
                json::JsonValue parsed{ nullptr };
                bool const parses = !text.empty() && json::JsonValue::TryParse(winrt::hstring{ text }, parsed);

                form.HasModel = (text.empty() || parses) && ci::MakePropertyEditModel(m_catalog.FindResource(std::wstring{ form.Resource.Text() }), parses ? parsed : nullptr, form.Model);
                BuildBodyFields();
            }

            form.BodyFields.Visibility(fields ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            form.Body.Visibility(fields ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to switch how the body is edited.")
    }

    void CiPage::WriteBodyFromFields() noexcept
    {
        try
        {
            if (!m_form || m_form->Body == nullptr || !m_form->HasModel)
            {
                return;
            }

            m_form->Body.Text(winrt::hstring{ ci::PropertyEditModelJson(m_form->Model) });
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to write the body.")
    }

    void CiPage::BuildBodyFields() noexcept
    {
        try
        {
            if (!m_form || m_form->BodyFields == nullptr)
            {
                return;
            }

            auto& form = *m_form;
            auto const host = form.BodyFields;
            host.Children().Clear();

            if (!form.HasModel)
            {
                controls::InfoBar bar{};
                bar.Message(res::GetString(L"CiFormBodyNotFields"));
                bar.Severity(controls::InfoBarSeverity::Informational);
                bar.IsClosable(false);
                bar.IsOpen(true);
                host.Children().Append(bar);
                return;
            }

            auto& model = form.Model;
            std::weak_ptr<Form> weak = m_form;

            auto columnTitle = [&](ci::EditColumn const& column)
            {
                return column.Title.empty() ? column.Path : m_catalog.Title(column.Title, column.TitleResource);
            };

            auto makeBox = [&, weak](size_t rowIndex, size_t columnIndex)
            {
                auto const& cell = model.Rows[rowIndex][columnIndex];

                controls::TextBox box{};
                box.Text(winrt::hstring{ cell.Text });
                box.PlaceholderText(cell.Kind == ci::EditCellKind::Missing ? res::GetString(L"CiFormBodyFieldMissing") : winrt::hstring{});

                if (cell.Kind == ci::EditCellKind::Json)
                {
                    box.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                    box.FontSize(12);
                }

                box.TextChanged([this, weak, rowIndex, columnIndex](foundation::IInspectable const& sender, auto&&)
                {
                    auto const owner = weak.lock();

                    if (owner == nullptr || owner != m_form || rowIndex >= owner->Model.Rows.size() || columnIndex >= owner->Model.Rows[rowIndex].size())
                    {
                        return;
                    }

                    owner->Model.Rows[rowIndex][columnIndex].Text = sender.as<controls::TextBox>().Text();
                    WriteBodyFromFields();
                });

                return box;
            };

            if (model.Columns.empty())
            {
                host.Children().Append(MakeLabel(res::GetString(L"CiFormBodyNoColumns"), 12, L"TextFillColorSecondaryBrush"));
                return;
            }

            if (!model.IsTable)
            {
                if (model.Rows.empty())
                {
                    ci::AddPropertyEditRow(model);
                }

                for (size_t column = 0; column < model.Columns.size(); column++)
                {
                    host.Children().Append(Labeled(winrt::hstring{ columnTitle(model.Columns[column]) }, makeBox(0, column)));
                }

                return;
            }

            // a table: one line per object, and a column per key
            constexpr size_t MaximumRowsShown{ 500 };
            constexpr double CellWidth{ 130 };

            if (model.Rows.size() > MaximumRowsShown)
            {
                host.Children().Append(MakeLabel(res::FormatString(L"CiFormBodyTooManyRowsFormat", static_cast<int32_t>(model.Rows.size())), 12, L"TextFillColorSecondaryBrush"));
                return;
            }

            controls::Grid table{};
            table.ColumnSpacing(6);
            table.RowSpacing(4);

            for (size_t column = 0; column <= model.Columns.size(); column++)
            {
                controls::ColumnDefinition definition{};
                definition.Width(column < model.Columns.size() ? xaml::GridLengthHelper::FromPixels(CellWidth) : xaml::GridLengthHelper::Auto());
                table.ColumnDefinitions().Append(definition);
            }

            for (size_t row = 0; row <= model.Rows.size(); row++)
            {
                controls::RowDefinition definition{};
                definition.Height(xaml::GridLengthHelper::Auto());
                table.RowDefinitions().Append(definition);
            }

            for (size_t column = 0; column < model.Columns.size(); column++)
            {
                auto heading = MakeLabel(winrt::hstring{ columnTitle(model.Columns[column]) }, 12, L"TextFillColorSecondaryBrush");
                heading.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                controls::Grid::SetColumn(heading, static_cast<int32_t>(column));
                table.Children().Append(heading);
            }

            for (size_t row = 0; row < model.Rows.size(); row++)
            {
                for (size_t column = 0; column < model.Columns.size(); column++)
                {
                    auto box = makeBox(row, column);
                    xaml::Automation::AutomationProperties::SetName(box, res::FormatString(L"CiFormBodyCellFormat", winrt::hstring{ columnTitle(model.Columns[column]) }, static_cast<int32_t>(row + 1)));
                    controls::Grid::SetRow(box, static_cast<int32_t>(row + 1));
                    controls::Grid::SetColumn(box, static_cast<int32_t>(column));
                    table.Children().Append(box);
                }

                controls::Button remove{};
                remove.Content(winrt::box_value(L"\uE74D"));
                remove.FontFamily(media::FontFamily{ L"Segoe Fluent Icons, Segoe MDL2 Assets" });
                remove.FontSize(12);
                remove.Padding(xaml::ThicknessHelper::FromLengths(8, 6, 8, 6));
                xaml::Automation::AutomationProperties::SetName(remove, res::FormatString(L"CiFormBodyRemoveRowFormat", static_cast<int32_t>(row + 1)));
                controls::ToolTipService::SetToolTip(remove, winrt::box_value(res::GetString(L"CiFormBodyRemoveRow")));
                remove.Click([this, weak, row](auto&&, auto&&)
                {
                    auto const owner = weak.lock();

                    if (owner == nullptr || owner != m_form || row >= owner->Model.Rows.size())
                    {
                        return;
                    }

                    owner->Model.Rows.erase(owner->Model.Rows.begin() + static_cast<ptrdiff_t>(row));
                    WriteBodyFromFields();
                    m_controls.FormHost.DispatcherQueue().TryEnqueue([this]() { BuildBodyFields(); });
                });
                controls::Grid::SetRow(remove, static_cast<int32_t>(row + 1));
                controls::Grid::SetColumn(remove, static_cast<int32_t>(model.Columns.size()));
                table.Children().Append(remove);
            }

            controls::ScrollViewer scroller{};
            scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
            scroller.HorizontalScrollMode(controls::ScrollMode::Auto);
            scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
            scroller.Content(table);
            host.Children().Append(scroller);

            auto add = MakeSmallButton(res::GetString(L"CiFormBodyAddRow"), L"\uE710");
            add.Click([this, weak](auto&&, auto&&)
            {
                auto const owner = weak.lock();

                if (owner == nullptr || owner != m_form)
                {
                    return;
                }

                ci::AddPropertyEditRow(owner->Model);
                WriteBodyFromFields();
                m_controls.FormHost.DispatcherQueue().TryEnqueue([this]() { BuildBodyFields(); });
            });
            host.Children().Append(add);
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to show the body as fields.")
    }

    std::optional<std::wstring> CiPage::CloseFormForReload() noexcept
    {
        if (!m_form)
        {
            return std::nullopt;
        }

        // an empty id is the custom message
        std::wstring id{};

        try
        {
            if (m_form->Message != nullptr)
            {
                id = m_form->Message->Id;
            }
        }
        catch (...)
        {
        }

        ShowRow(0);
        m_form.reset();
        return id;
    }

    _Use_decl_annotations_
    void CiPage::ReopenFormAfterReload(std::optional<std::wstring> const& messageId) noexcept
    {
        if (!messageId.has_value())
        {
            return;
        }

        if (messageId->empty())
        {
            ShowForm(nullptr);
        }
        else if (auto const message = m_catalog.FindMessage(*messageId); message != nullptr)
        {
            ShowForm(message);
        }
    }

    _Use_decl_annotations_
    void CiPage::ShowForm(ci::MessageDefinition const* message) noexcept
    {
        try
        {
            m_selectedRow = 0;
            m_form = std::make_shared<Form>();
            auto& form = *m_form;
            form.Message = message;

            m_controls.InspectorTabs.Visibility(xaml::Visibility::Collapsed);
            m_controls.InspectorContent.Visibility(xaml::Visibility::Collapsed);
            m_controls.FormHost.Visibility(xaml::Visibility::Visible);
            m_controls.InspectorDirection.Visibility(xaml::Visibility::Collapsed);

            m_controls.InspectorTitle.Text(message == nullptr ? res::GetString(L"CiRequestCustom") : winrt::hstring{ m_catalog.Title(message->Title, message->TitleResource) });
            m_controls.InspectorSubtitle.Text(message == nullptr ? res::GetString(L"CiCustomDescription") : winrt::hstring{ m_catalog.Title(message->Description, message->DescriptionResource) });
            m_controls.InspectorSubtitle.Visibility(m_controls.InspectorSubtitle.Text().empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            m_controls.InspectorChips.Children().Clear();

            if (message != nullptr)
            {
                m_controls.InspectorChips.Children().Append(MakeChip(winrt::hstring{ std::format(L"0x{:02X}", message->SubId2) }));

                if (message->ChangesDevice)
                {
                    m_controls.InspectorChips.Children().Append(MakeChip(res::GetString(L"CiChipChangesDevice"), L"SystemFillColorCautionBrush"));
                }
            }

            controls::StackPanel panel{};
            panel.Spacing(12);
            panel.Padding(xaml::ThicknessHelper::FromLengths(0, 4, 8, 12));

            auto const device = SelectedDevice();
            auto const muid = m_host.Muid ? m_host.Muid() : 0;

            if (muid == 0)
            {
                controls::InfoBar bar{};
                bar.Message(res::GetString(L"CiNoDeviceOpen"));
                bar.Severity(controls::InfoBarSeverity::Warning);
                bar.IsOpen(true);
                bar.IsClosable(false);
                panel.Children().Append(bar);
            }

            // ------------------------------------------------------------ where it goes
            controls::Grid addressing{};
            addressing.ColumnSpacing(12);
            addressing.RowSpacing(12);
            addressing.ColumnDefinitions().Append(controls::ColumnDefinition{});
            addressing.ColumnDefinitions().Append(controls::ColumnDefinition{});

            form.To = controls::ComboBox{};
            form.To.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            bool const broadcastFirst = message != nullptr && message->Id == L"Discovery";

            if (message == nullptr || message->MayBroadcast)
            {
                form.To.Items().Append(Choice(res::GetString(L"CiEveryone"), winrt::box_value(ci::BroadcastMuid)));
            }

            for (auto const& known : m_devices)
            {
                form.To.Items().Append(Choice(winrt::hstring{ DeviceName(known.Muid) + L"  " + ci::MuidText(known.Muid) }, winrt::box_value(known.Muid)));
            }

            int32_t toIndex{ form.To.Items().Size() > 0 ? 0 : -1 };

            if (!broadcastFirst)
            {
                for (uint32_t i = 0; i < form.To.Items().Size(); i++)
                {
                    if (winrt::unbox_value_or<uint32_t>(form.To.Items().GetAt(i).as<controls::ComboBoxItem>().Tag(), 0) == m_selectedDeviceMuid)
                    {
                        toIndex = static_cast<int32_t>(i);
                    }
                }
            }

            form.To.SelectedIndex(toIndex);
            form.To.PlaceholderText(res::GetString(L"CiFormNoDevices"));

            auto toPanel = Labeled(res::GetString(L"CiFormTo"), form.To);
            addressing.Children().Append(toPanel);

            form.DeviceId = controls::ComboBox{};
            form.DeviceId.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            bool const anyAddress = message == nullptr;

            if (anyAddress || message->AllowsFunctionBlock)
            {
                form.DeviceId.Items().Append(Choice(res::GetString(L"CiDeviceIdFunctionBlock"), winrt::box_value(static_cast<uint32_t>(ci::DeviceIdFunctionBlock))));
            }

            if (anyAddress || message->AllowsGroup)
            {
                form.DeviceId.Items().Append(Choice(res::GetString(L"CiDeviceIdGroup"), winrt::box_value(static_cast<uint32_t>(ci::DeviceIdGroup))));
            }

            if (anyAddress || message->AllowsChannel)
            {
                for (uint32_t channel = 0; channel < 16; channel++)
                {
                    form.DeviceId.Items().Append(Choice(res::FormatString(L"CiDeviceIdChannelFormat", static_cast<int32_t>(channel) + 1), winrt::box_value(channel)));
                }
            }

            form.DeviceId.SelectedIndex(0);

            auto deviceIdPanel = Labeled(res::GetString(L"CiFormDeviceId"), form.DeviceId);
            controls::Grid::SetColumn(deviceIdPanel, 1);

            if (form.DeviceId.Items().Size() > 1)
            {
                addressing.Children().Append(deviceIdPanel);
            }
            else
            {
                controls::Grid::SetColumnSpan(toPanel, 2);
            }

            form.Version = controls::ComboBox{};
            form.Version.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            form.Version.Items().Append(Choice(res::GetString(L"CiValue_Version_1"), winrt::box_value(static_cast<uint32_t>(1))));
            form.Version.Items().Append(Choice(res::GetString(L"CiValue_Version_2"), winrt::box_value(static_cast<uint32_t>(2))));

            // a device is written to in the format it used itself, because a format 1 device may
            // drop a longer format 2 message
            form.Version.SelectedIndex(device != nullptr && device->Version == 1 && !broadcastFirst ? 0 : 1);

            controls::RowDefinition second{};
            second.Height(xaml::GridLengthHelper::Auto());
            addressing.RowDefinitions().Append(controls::RowDefinition{});
            addressing.RowDefinitions().Append(second);

            auto versionPanel = Labeled(res::GetString(L"CiFormVersion"), form.Version, res::GetString(L"CiFormVersionHelp"));
            controls::Grid::SetRow(versionPanel, 1);
            controls::Grid::SetColumnSpan(versionPanel, 2);
            addressing.Children().Append(versionPanel);

            panel.Children().Append(addressing);

            // ------------------------------------------------------------ what it says
            if (message == nullptr)
            {
                form.SubId2 = controls::TextBox{};
                form.SubId2.PlaceholderText(L"50");
                form.SubId2.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                panel.Children().Append(Labeled(res::GetString(L"CiFormSubId2"), form.SubId2, res::GetString(L"CiFormSubId2Help")));

                form.Data = controls::TextBox{};
                form.Data.AcceptsReturn(true);
                form.Data.TextWrapping(xaml::TextWrapping::Wrap);
                form.Data.MinHeight(80);
                form.Data.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                panel.Children().Append(Labeled(res::GetString(L"CiFormData"), form.Data, res::GetString(L"CiFormDataHelp")));
            }
            else if (message->Form == L"propertyExchange")
            {
                form.IsPropertyExchange = true;
                form.RequestId = m_nextRequestId;

                form.Resource = controls::ComboBox{};
                form.Resource.IsEditable(true);
                form.Resource.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                form.Resource.PlaceholderText(res::GetString(L"CiFormResourcePlaceholder"));
                auto resourcePanel = Labeled(res::GetString(L"CiFormResource"), form.Resource, res::GetString(L"CiFormResourceHelp"));

                // beside To when there's room, as in the design
                if (form.DeviceId.Items().Size() <= 1)
                {
                    controls::Grid::SetColumnSpan(toPanel, 1);
                    controls::Grid::SetColumn(resourcePanel, 1);
                    addressing.Children().Append(resourcePanel);
                }
                else
                {
                    panel.Children().Append(resourcePanel);
                }

                // the request ID beside the format
                form.RequestIdBox = controls::NumberBox{};
                form.RequestIdBox.Minimum(0);
                form.RequestIdBox.Maximum(127);
                form.RequestIdBox.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Compact);
                form.RequestIdBox.Value(form.RequestId);
                auto requestIdPanel = Labeled(res::GetString(L"CiFormRequestId"), form.RequestIdBox, res::GetString(L"CiFormRequestIdHelp"));
                controls::Grid::SetColumnSpan(versionPanel, 1);
                controls::Grid::SetRow(requestIdPanel, 1);
                controls::Grid::SetColumn(requestIdPanel, 1);
                addressing.Children().Append(requestIdPanel);

                controls::Grid paging{};
                paging.ColumnSpacing(12);

                for (int i = 0; i < 3; i++)
                {
                    paging.ColumnDefinitions().Append(controls::ColumnDefinition{});
                }

                form.ResId = controls::TextBox{};
                form.ResId.PlaceholderText(res::GetString(L"CiFormResIdPlaceholder"));
                paging.Children().Append(Labeled(res::GetString(L"CiFormResId"), form.ResId));

                form.Offset = controls::NumberBox{};
                form.Offset.PlaceholderText(res::GetString(L"CiFormPagingPlaceholder"));
                form.Offset.Minimum(0);
                form.Offset.Maximum(1000000);
                form.Offset.Value(std::numeric_limits<double>::quiet_NaN());
                auto offsetPanel = Labeled(res::GetString(L"CiFormOffset"), form.Offset);
                controls::Grid::SetColumn(offsetPanel, 1);
                paging.Children().Append(offsetPanel);

                form.Limit = controls::NumberBox{};
                form.Limit.PlaceholderText(res::GetString(L"CiFormPagingPlaceholder"));
                form.Limit.Minimum(1);
                form.Limit.Maximum(1000000);
                form.Limit.Value(std::numeric_limits<double>::quiet_NaN());
                auto limitPanel = Labeled(res::GetString(L"CiFormLimit"), form.Limit);
                controls::Grid::SetColumn(limitPanel, 2);
                paging.Children().Append(limitPanel);

                panel.Children().Append(paging);

                if (message->Id == L"PropertySubscriptionInquiry")
                {
                    form.Command = controls::ComboBox{};
                    form.Command.Items().Append(Choice(res::GetString(L"CiFormCommandStart"), winrt::box_value(winrt::hstring{ L"start" })));
                    form.Command.Items().Append(Choice(res::GetString(L"CiFormCommandEnd"), winrt::box_value(winrt::hstring{ L"end" })));
                    form.Command.SelectedIndex(0);
                    panel.Children().Append(Labeled(res::GetString(L"CiFormCommand"), form.Command, res::GetString(L"CiFormCommandHelp")));
                }

                form.EditHeader = controls::CheckBox{};
                form.EditHeader.Content(winrt::box_value(res::GetString(L"CiFormEditHeaderOn")));
                form.EditHeader.MinWidth(0);

                form.Header = controls::TextBox{};
                form.Header.AcceptsReturn(true);
                form.Header.TextWrapping(xaml::TextWrapping::Wrap);
                form.Header.IsReadOnly(true);
                form.Header.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                form.Header.FontSize(12);

                controls::StackPanel headerPanel{};
                headerPanel.Spacing(4);
                {
                    // the heading, with "edit by hand" beside it
                    controls::Grid heading{};
                    heading.ColumnDefinitions().Append(controls::ColumnDefinition{});
                    controls::ColumnDefinition right{};
                    right.Width(xaml::GridLengthHelper::Auto());
                    heading.ColumnDefinitions().Append(right);
                    heading.Children().Append(MakeLabel(res::GetString(L"CiFormHeader"), 12, L"TextFillColorSecondaryBrush"));
                    controls::Grid::SetColumn(form.EditHeader, 1);
                    heading.Children().Append(form.EditHeader);
                    headerPanel.Children().Append(heading);
                }
                headerPanel.Children().Append(form.Header);
                panel.Children().Append(headerPanel);

                if (message->Id == L"PropertySetDataInquiry")
                {
                    form.Body = controls::TextBox{};
                    form.Body.AcceptsReturn(true);
                    form.Body.TextWrapping(xaml::TextWrapping::Wrap);
                    form.Body.MinHeight(120);
                    form.Body.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                    form.Body.FontSize(12);
                    xaml::Automation::AutomationProperties::SetName(form.Body, res::GetString(L"CiFormBody"));
                    xaml::Automation::AutomationProperties::SetHelpText(form.Body, res::GetString(L"CiFormBodyHelp"));

                    form.BodyFields = controls::StackPanel{};
                    form.BodyFields.Spacing(8);

                    controls::StackPanel bodyPanel{};
                    bodyPanel.Spacing(6);
                    {
                        // the heading, with Fields or JSON beside it
                        controls::Grid heading{};
                        heading.ColumnDefinitions().Append(controls::ColumnDefinition{});
                        controls::ColumnDefinition right{};
                        right.Width(xaml::GridLengthHelper::Auto());
                        heading.ColumnDefinitions().Append(right);
                        auto title = MakeLabel(res::GetString(L"CiFormBody"), 12, L"TextFillColorSecondaryBrush");
                        title.VerticalAlignment(xaml::VerticalAlignment::Center);
                        heading.Children().Append(title);

                        auto modes = MakeSegmented(res::GetString(L"CiFormBodyEditAs"), { res::GetString(L"CiFormBodyFields"), res::GetString(L"CiFormBodyJson") }, 0,
                            [this](size_t chosen)
                            {
                                if (m_form)
                                {
                                    m_form->ModeChosen = true;
                                }

                                ShowBodyAs(chosen == 0);
                            });
                        controls::Grid::SetColumn(modes, 1);
                        heading.Children().Append(modes);
                        bodyPanel.Children().Append(heading);
                    }

                    // where the body came from goes first, since a long list pushes anything below it out of sight
                    form.BodySource = MakeLabel({}, 11, L"TextFillColorTertiaryBrush");
                    form.BodySource.TextWrapping(xaml::TextWrapping::Wrap);
                    bodyPanel.Children().Append(form.BodySource);
                    bodyPanel.Children().Append(form.BodyFields);
                    bodyPanel.Children().Append(form.Body);
                    bodyPanel.Children().Append(MakeLabel(res::GetString(L"CiFormBodyHelp"), 11, L"TextFillColorTertiaryBrush"));
                    panel.Children().Append(bodyPanel);
                }

                if (device != nullptr && (device->Categories & 0x08) != 0 && !device->HasResources && !device->AskedForResources)
                {
                    AskForResourceList(device->Muid);
                }

                UpdateFormResources();
            }
            else
            {
                // short number fields sit three to a row, as in the design; anything else ends the row
                controls::Grid numbers{ nullptr };
                int32_t numbersInRow{ 0 };

                auto addNumber = [&](xaml::FrameworkElement const& labeled)
                {
                    if (numbers == nullptr || numbersInRow == 3)
                    {
                        numbers = controls::Grid{};
                        numbers.ColumnSpacing(12);

                        for (int i = 0; i < 3; i++)
                        {
                            numbers.ColumnDefinitions().Append(controls::ColumnDefinition{});
                        }

                        numbersInRow = 0;
                        panel.Children().Append(numbers);
                    }

                    controls::Grid::SetColumn(labeled, numbersInRow++);
                    numbers.Children().Append(labeled);
                };

                for (auto const& field : message->Fields)
                {
                    if (!field.LengthOf.empty() || !field.CountOf.empty() || field.Type == ci::FieldType::List)
                    {
                        continue;
                    }

                    bool const isNumber = field.Type == ci::FieldType::UInt7 || field.Type == ci::FieldType::UInt14 || field.Type == ci::FieldType::UInt28 || field.Type == ci::FieldType::Muid;

                    if (!isNumber || (m_catalog.ValuesFor(field) != nullptr && field.Type == ci::FieldType::UInt7))
                    {
                        numbers = nullptr;
                    }

                    Form::Field input{};
                    input.Definition = &field;

                    auto const title = winrt::hstring{ FieldTitle(field) };
                    winrt::hstring help{ field.SinceVersion > 1 ? res::FormatString(L"CiFormSinceVersionFormat", static_cast<int32_t>(field.SinceVersion)) : winrt::hstring{} };

                    if (auto const description = m_catalog.Title(field.Description, field.DescriptionResource); !description.empty())
                    {
                        help = help.empty() ? winrt::hstring{ description } : winrt::hstring{ description + L" " + std::wstring{ help } };
                    }

                    // a default can name something only the app knows
                    uint32_t defaultNumber{ 0 };

                    if (field.Default == L"$app.muid") defaultNumber = muid;
                    else if (field.Default == L"$device.muid") defaultNumber = m_selectedDeviceMuid;
                    else if (field.Default == L"$session.nextRequestId") defaultNumber = m_nextRequestId;
                    else ci::ParseCatalogNumber(field.Default, defaultNumber);

                    auto const values = m_catalog.ValuesFor(field);

                    if (field.Type == ci::FieldType::Flags7 && values != nullptr)
                    {
                        input.Kind = Form::Input::Flags;
                        controls::StackPanel flags{};

                        for (auto const& entry : values->Entries)
                        {
                            if (entry.IsRange)
                            {
                                continue;
                            }

                            controls::CheckBox box{};
                            box.Content(winrt::box_value(winrt::hstring{ m_catalog.Title(entry.Title, entry.TitleResource) }));
                            box.IsChecked((defaultNumber & entry.From) == entry.From);
                            box.Click([this](auto&&, auto&&) { UpdateFormPreview(); });
                            flags.Children().Append(box);
                            input.Flags.emplace_back(box, entry.From);
                        }

                        panel.Children().Append(Labeled(title, flags, help));
                    }
                    else if (field.Type == ci::FieldType::MessageRef || (values != nullptr && !values->IsFlags && field.Type == ci::FieldType::UInt7))
                    {
                        input.Kind = Form::Input::Choice;
                        input.Choice = controls::ComboBox{};
                        input.Choice.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

                        if (field.Type == ci::FieldType::MessageRef)
                        {
                            for (auto const& entry : m_catalog.Messages())
                            {
                                input.Choice.Items().Append(Choice(winrt::hstring{ std::format(L"{:02X}  {}", entry.SubId2, m_catalog.Title(entry.Title, entry.TitleResource)) }, winrt::box_value(static_cast<uint32_t>(entry.SubId2))));
                            }
                        }
                        else
                        {
                            for (auto const& entry : values->Entries)
                            {
                                if (!entry.IsRange)
                                {
                                    input.Choice.Items().Append(Choice(winrt::hstring{ std::format(L"{:02X}  {}", entry.From, m_catalog.Title(entry.Title, entry.TitleResource)) }, winrt::box_value(entry.From)));
                                }
                            }
                        }

                        input.Choice.SelectedIndex(0);

                        for (uint32_t i = 0; i < input.Choice.Items().Size(); i++)
                        {
                            if (winrt::unbox_value_or<uint32_t>(input.Choice.Items().GetAt(i).as<controls::ComboBoxItem>().Tag(), 0) == defaultNumber)
                            {
                                input.Choice.SelectedIndex(static_cast<int32_t>(i));
                            }
                        }

                        input.Choice.SelectionChanged([this](auto&&, auto&&) { UpdateFormPreview(); });
                        panel.Children().Append(Labeled(title, input.Choice, help));
                    }
                    else if (field.Type == ci::FieldType::UInt7 || field.Type == ci::FieldType::UInt14 || field.Type == ci::FieldType::UInt28 || field.Type == ci::FieldType::Muid)
                    {
                        input.Kind = Form::Input::Number;
                        input.Number = controls::NumberBox{};
                        input.Number.Minimum(0);
                        input.Number.Maximum(field.Type == ci::FieldType::UInt7 ? 127 : field.Type == ci::FieldType::UInt14 ? 16383 : 0x0FFFFFFF);
                        input.Number.Value(defaultNumber);
                        input.Number.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Compact);
                        input.Number.ValueChanged([this](auto&&, auto&&) { UpdateFormPreview(); });
                        addNumber(Labeled(title, input.Number, help));
                    }
                    else
                    {
                        bool const hex = field.Type == ci::FieldType::Bytes || field.Type == ci::FieldType::Bitmap || field.Type == ci::FieldType::ManufacturerId || field.Type == ci::FieldType::ProfileId;
                        input.Kind = hex ? Form::Input::Hex : Form::Input::Text;
                        input.Text = controls::TextBox{};

                        if (hex)
                        {
                            input.Text.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });

                            if (field.Type == ci::FieldType::ManufacturerId)
                            {
                                input.Text.Text(L"00 00 41");
                            }
                            else if (field.Type == ci::FieldType::ProfileId)
                            {
                                input.Text.PlaceholderText(L"7E 31 00 01 01");
                            }
                            else if (field.Length > 0)
                            {
                                input.Text.Text(winrt::hstring{ ci::HexBytes(std::vector<uint8_t>(field.Length, 0)) });
                            }
                        }
                        else
                        {
                            input.Text.AcceptsReturn(field.Type != ci::FieldType::Text);
                            input.Text.TextWrapping(xaml::TextWrapping::Wrap);
                        }

                        input.Text.TextChanged([this](auto&&, auto&&) { UpdateFormPreview(); });

                        if (field.Type == ci::FieldType::ProfileId)
                        {
                            help = res::GetString(L"CiFormProfileHelp");
                        }

                        panel.Children().Append(Labeled(title, input.Text, help));
                    }

                    form.Fields.push_back(std::move(input));
                }
            }

            // ------------------------------------------------------------ the bytes, then send
            form.Preview = MakeMono(L"", 12);
            form.Preview.TextWrapping(xaml::TextWrapping::Wrap);

            controls::Border previewBorder{};
            previewBorder.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
            previewBorder.Padding(xaml::ThicknessHelper::FromLengths(10, 8, 10, 8));
            previewBorder.Background(::midiapp::ThemeBrushes::Current().Get(L"SubtleFillColorSecondaryBrush"));
            previewBorder.Child(form.Preview);
            form.Problem = MakeLabel(L"", 12, L"SystemFillColorCriticalBrush");

            {
                // the heading, how much it is, and a way to copy the bytes
                controls::Grid heading{};
                heading.ColumnSpacing(12);
                controls::ColumnDefinition left{};
                left.Width(xaml::GridLengthHelper::Auto());
                heading.ColumnDefinitions().Append(left);
                heading.ColumnDefinitions().Append(controls::ColumnDefinition{});
                controls::ColumnDefinition right{};
                right.Width(xaml::GridLengthHelper::Auto());
                heading.ColumnDefinitions().Append(right);
                heading.Children().Append(MakeLabel(res::GetString(L"CiFormPreview"), 12, L"TextFillColorSecondaryBrush"));
                controls::Grid::SetColumn(form.Problem, 1);
                heading.Children().Append(form.Problem);

                auto copy = MakeSmallButton(res::GetString(L"CiCopy"), L"\uE8C8");
                copy.Click([this](auto&&, auto&&)
                {
                    if (m_form && m_form->Preview != nullptr)
                    {
                        CopyText(std::wstring{ m_form->Preview.Text() });
                    }
                });
                controls::Grid::SetColumn(copy, 2);
                heading.Children().Append(copy);

                controls::StackPanel previewPanel{};
                previewPanel.Spacing(4);
                previewPanel.Children().Append(heading);
                previewPanel.Children().Append(previewBorder);
                panel.Children().Append(previewPanel);
            }


            controls::StackPanel actions{};
            actions.Orientation(controls::Orientation::Horizontal);
            actions.Spacing(8);

            form.Send = controls::Button{};
            {
                controls::StackPanel content{};
                content.Orientation(controls::Orientation::Horizontal);
                content.Spacing(8);
                controls::FontIcon icon{};
                icon.Glyph(L"\uE724");
                icon.FontSize(14);
                content.Children().Append(icon);
                controls::TextBlock text{};
                text.Text(res::GetString(L"CiFormSend"));
                content.Children().Append(text);
                form.Send.Content(content);
                xaml::Automation::AutomationProperties::SetName(form.Send, res::GetString(L"CiFormSend"));
            }
            form.Send.Style(xaml::Application::Current().Resources().Lookup(winrt::box_value(L"AccentButtonStyle")).as<xaml::Style>());
            form.Send.MinWidth(110);
            form.Send.Click([this](auto&&, auto&&) { SendForm(); });

            winrt::Microsoft::UI::Xaml::Input::KeyboardAccelerator sendKey{};
            sendKey.Key(winrt::Windows::System::VirtualKey::Enter);
            sendKey.Modifiers(winrt::Windows::System::VirtualKeyModifiers::Control);
            form.Send.KeyboardAccelerators().Append(sendKey);

            form.Edit = MakeSmallButton(res::GetString(L"CiEditOnMessagesPage"), L"\uE70F");
            form.Edit.Click([this](auto&&, auto&&)
            {
                if (!m_form || m_form->LastPayloads.empty() || !m_host.EditOnMessagesPage)
                {
                    return;
                }

                std::wstring text{};

                for (auto const& payload : m_form->LastPayloads)
                {
                    std::vector<uint8_t> bytes{ 0xF0 };
                    bytes.insert(bytes.end(), payload.begin(), payload.end());
                    bytes.push_back(0xF7);
                    text += ci::HexBytes(bytes) + L"\n";
                }

                m_host.EditOnMessagesPage(text, false);
            });

            actions.Children().Append(form.Send);
            actions.Children().Append(form.Edit);
            actions.Children().Append(MakeLabel(res::GetString(L"CiFormSendHint"), 11, L"TextFillColorTertiaryBrush"));
            panel.Children().Append(actions);

            // anything that changes the bytes updates the preview
            for (auto const& box : { form.To, form.DeviceId, form.Version, form.Resource, form.Command })
            {
                if (box != nullptr)
                {
                    box.SelectionChanged([this](auto&&, auto&&) { UpdateFormPreview(); });
                }
            }

            for (auto const& text : { form.ResId, form.Header, form.Body, form.SubId2, form.Data })
            {
                if (text != nullptr)
                {
                    text.TextChanged([this](auto&&, auto&&) { UpdateFormPreview(); });
                }
            }

            for (auto const& number : { form.Offset, form.Limit })
            {
                if (number != nullptr)
                {
                    number.ValueChanged([this](auto&&, auto&&) { UpdateFormPreview(); });
                }
            }

            if (form.Resource != nullptr)
            {
                form.Resource.TextSubmitted([this](auto&&, auto&&) { UpdateFormPreview(); });
            }

            if (form.RequestIdBox != nullptr)
            {
                form.RequestIdBox.ValueChanged([this](controls::NumberBox const& box, auto&&)
                {
                    if (m_form && !std::isnan(box.Value()))
                    {
                        // the next requests carry on from the one chosen here
                        m_form->RequestId = static_cast<uint8_t>(std::clamp(box.Value(), 0.0, 127.0));
                        m_nextRequestId = m_form->RequestId;
                        UpdateFormPreview();
                    }
                });
            }

            if (form.Body != nullptr)
            {
                // after the box has its new text, so a choice from the list is read as chosen
                auto prefill = [this](auto&&, auto&&)
                {
                    m_controls.FormHost.DispatcherQueue().TryEnqueue([this]() { PrefillSetBody(); });
                };

                form.To.SelectionChanged(prefill);
                form.Resource.SelectionChanged(prefill);
                form.Resource.TextSubmitted([this](auto&&, auto&&) { m_controls.FormHost.DispatcherQueue().TryEnqueue([this]() { PrefillSetBody(); }); });
                form.ResId.LostFocus(prefill);
            }

            if (form.EditHeader != nullptr)
            {
                form.EditHeader.Click([this](auto&&, auto&&)
                {
                    if (m_form && m_form->Header)
                    {
                        m_form->Header.IsReadOnly(!winrt::unbox_value_or<bool>(m_form->EditHeader.IsChecked(), false));
                    }

                    UpdateFormPreview();
                });
            }

            m_controls.FormHost.Content(panel);
            m_controls.FormHost.ChangeView(nullptr, 0.0, nullptr, true);

            if (form.Body != nullptr)
            {
                PrefillSetBody();
            }

            UpdateFormPreview();
            UpdateCount();
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to show the request form.")
    }

    void CiPage::UpdateFormResources() noexcept
    {
        try
        {
            if (!m_form || m_form->Resource == nullptr)
            {
                return;
            }

            auto const box = m_form->Resource;
            auto const text = box.Text();

            box.Items().Clear();

            if (auto const device = FindDevice(TagNumber(m_form->To).value_or(m_selectedDeviceMuid)))
            {
                for (auto const& resource : device->Resources)
                {
                    box.Items().Append(winrt::box_value(winrt::hstring{ resource.Name }));
                }
            }

            for (auto const& name : { L"DeviceInfo", L"ResourceList" })
            {
                bool found{ false };

                for (auto const& item : box.Items())
                {
                    found = found || winrt::unbox_value_or<winrt::hstring>(item, L"") == name;
                }

                if (!found)
                {
                    box.Items().Append(winrt::box_value(winrt::hstring{ name }));
                }
            }

            if (text.empty())
            {
                box.SelectedIndex(0);
            }
            else
            {
                box.Text(text);
            }

            UpdateFormPreview();
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to list the device's resources.")
    }

    _Use_decl_annotations_
    void CiPage::AskForResourceList(uint32_t muid) noexcept
    {
        try
        {
            auto const device = FindDevice(muid);
            auto const message = m_catalog.FindMessage(L"PropertyGetDataInquiry");
            auto const source = m_host.Muid ? m_host.Muid() : 0;

            if (device == nullptr || message == nullptr || source == 0)
            {
                return;
            }

            device->AskedForResources = true;

            ci::FieldValues values{};
            values[L"requestId"].Number = NextRequestId();
            values[L"header"].Bytes = ci::ToAsciiJson(LR"({"resource":"ResourceList"})");
            values[L"chunkCount"].Number = 1;
            values[L"chunkNumber"].Number = 1;
            values[L"body"].Bytes = std::vector<uint8_t>{};

            ci::EncodeHeader header{};
            header.Version = device->Version == 1 ? 1 : 2;
            header.SourceMuid = source;
            header.DestinationMuid = muid;

            std::vector<uint8_t> payload{};
            std::vector<ci::EncodeProblem> problems{};
            ci::EncodeCapabilityInquiryMessage(m_catalog, *message, header, values, payload, problems);
            SendPayload(payload);

            if (m_form)
            {
                // the form's request goes out after this one, so it takes the next ID
                SetFormRequestId(m_nextRequestId);
            }
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to ask for the resource list.")
    }

    _Use_decl_annotations_
    bool CiPage::BuildFormPayloads(std::vector<std::vector<uint8_t>>& payloads, std::wstring& problem) noexcept
    {
        payloads.clear();
        problem.clear();

        try
        {
            if (!m_form)
            {
                return false;
            }

            auto& form = *m_form;
            auto const source = m_host.Muid ? m_host.Muid() : 0;
            auto const destination = TagNumber(form.To);

            if (source == 0)
            {
                problem = res::GetString(L"CiNoDeviceOpen");
                return false;
            }

            if (!destination.has_value())
            {
                problem = res::GetString(L"CiFormChooseDevice");
                return false;
            }

            ci::EncodeHeader header{};
            header.SourceMuid = source;
            header.DestinationMuid = *destination;
            header.DeviceId = static_cast<uint8_t>(TagNumber(form.DeviceId).value_or(ci::DeviceIdFunctionBlock));
            header.Version = static_cast<uint8_t>(TagNumber(form.Version).value_or(2));

            auto const device = FindDevice(*destination);
            auto const maximum = device != nullptr && device->MaxSysEx > 0 ? device->MaxSysEx : 0u;

            if (form.Message == nullptr)
            {
                std::vector<uint8_t> subId2{};
                std::vector<uint8_t> data{};

                if (!ParseHex(std::wstring_view{ form.SubId2.Text() }, subId2) || subId2.size() != 1 || subId2[0] > 0x7F)
                {
                    problem = res::GetString(L"CiFormBadSubId2");
                    return false;
                }

                if (!ParseHex(std::wstring_view{ form.Data.Text() }, data))
                {
                    problem = res::GetString(L"CiFormBadHex");
                    return false;
                }

                std::vector<uint8_t> payload{ ci::UniversalNonRealTime, header.DeviceId, ci::SubId1CapabilityInquiry, subId2[0], header.Version };
                ci::AppendSevenBitValue(payload, header.SourceMuid, 4);
                ci::AppendSevenBitValue(payload, header.DestinationMuid, 4);
                payload.insert(payload.end(), data.begin(), data.end());

                if (std::any_of(data.begin(), data.end(), [](uint8_t b) { return b > 0x7F; }))
                {
                    problem = res::GetString(L"CiFormNotSevenBit");
                }

                payloads.push_back(std::move(payload));
                return problem.empty();
            }

            if (form.IsPropertyExchange)
            {
                std::wstring headerText{};

                if (winrt::unbox_value_or<bool>(form.EditHeader.IsChecked(), false))
                {
                    headerText = form.Header.Text();
                }
                else
                {
                    json::JsonObject built{};
                    auto const resource = std::wstring{ form.Resource.Text() };

                    if (!resource.empty())
                    {
                        built.Insert(L"resource", json::JsonValue::CreateStringValue(resource));
                    }

                    if (!form.ResId.Text().empty())
                    {
                        built.Insert(L"resId", json::JsonValue::CreateStringValue(form.ResId.Text()));
                    }

                    if (form.Command != nullptr)
                    {
                        if (auto const item = form.Command.SelectedItem().try_as<controls::ComboBoxItem>())
                        {
                            built.Insert(L"command", json::JsonValue::CreateStringValue(winrt::unbox_value_or<winrt::hstring>(item.Tag(), L"start")));
                        }
                    }

                    if (!std::isnan(form.Offset.Value()))
                    {
                        built.Insert(L"offset", json::JsonValue::CreateNumberValue(std::floor(form.Offset.Value())));
                    }

                    if (!std::isnan(form.Limit.Value()))
                    {
                        built.Insert(L"limit", json::JsonValue::CreateNumberValue(std::floor(form.Limit.Value())));
                    }

                    headerText = built.Stringify();
                    form.Header.Text(winrt::hstring{ headerText });
                }

                json::JsonObject parsed{ nullptr };

                if (!json::JsonObject::TryParse(winrt::hstring{ headerText }, parsed))
                {
                    problem = res::GetString(L"CiFormHeaderNotJson");
                    return false;
                }

                std::vector<uint8_t> body{};

                if (form.Body != nullptr)
                {
                    body = ci::ToAsciiJson(std::wstring_view{ form.Body.Text() });
                }

                auto const headerBytes = ci::ToAsciiJson(headerText);

                // a long Set goes in chunks sized to what the device said it can take
                size_t chunkBody = body.size();

                if (maximum > 0)
                {
                    auto const fixed = 2 + ci::CommonHeaderByteCount + 1 + 2 + headerBytes.size() + 6;

                    if (fixed >= maximum)
                    {
                        problem = res::FormatString(L"CiFormTooLongFormat", static_cast<int32_t>(fixed), static_cast<int32_t>(maximum));
                        return false;
                    }

                    chunkBody = std::max<size_t>(1, maximum - fixed);
                }

                auto const chunkCount = body.empty() ? 1 : static_cast<uint16_t>((body.size() + chunkBody - 1) / chunkBody);

                for (uint16_t chunk = 1; chunk <= chunkCount; chunk++)
                {
                    auto const start = static_cast<size_t>(chunk - 1) * chunkBody;
                    auto const end = std::min(body.size(), start + chunkBody);

                    ci::FieldValues values{};
                    values[L"requestId"].Number = form.RequestId;
                    values[L"header"].Bytes = chunk == 1 ? headerBytes : std::vector<uint8_t>{};
                    values[L"chunkCount"].Number = chunkCount;
                    values[L"chunkNumber"].Number = chunk;
                    values[L"body"].Bytes = std::vector<uint8_t>{ body.begin() + start, body.begin() + end };

                    std::vector<uint8_t> payload{};
                    std::vector<ci::EncodeProblem> problems{};

                    if (!ci::EncodeCapabilityInquiryMessage(m_catalog, *form.Message, header, values, payload, problems))
                    {
                        problem = res::GetString(problems.front().Kind == ci::EncodeProblemKind::NotSevenBit ? L"CiFormNotSevenBit" : L"CiFormCannotBuild");
                    }

                    payloads.push_back(std::move(payload));
                }

                return problem.empty();
            }

            ci::FieldValues values{};

            for (auto const& input : form.Fields)
            {
                auto const& field = *input.Definition;
                ci::FieldValue value{};

                switch (input.Kind)
                {
                case Form::Input::Number:
                    if (std::isnan(input.Number.Value()))
                    {
                        problem = res::FormatString(L"CiFormMissingFormat", FieldTitle(field));
                        return false;
                    }

                    value.Number = static_cast<uint64_t>(std::max(0.0, std::floor(input.Number.Value())));
                    break;

                case Form::Input::Choice:
                    value.Number = TagNumber(input.Choice).value_or(0);
                    break;

                case Form::Input::Flags:
                {
                    uint64_t bits{ 0 };

                    for (auto const& [box, bit] : input.Flags)
                    {
                        auto const checked = box.IsChecked();

                        if (checked != nullptr && checked.Value())
                        {
                            bits |= bit;
                        }
                    }

                    value.Number = bits;
                    break;
                }

                case Form::Input::Hex:
                {
                    std::vector<uint8_t> bytes{};

                    if (!ParseHex(std::wstring_view{ input.Text.Text() }, bytes))
                    {
                        problem = res::FormatString(L"CiFormBadHexFormat", FieldTitle(field));
                        return false;
                    }

                    value.Bytes = std::move(bytes);
                    break;
                }

                default:
                    value.Bytes = ci::ToAsciiJson(std::wstring_view{ input.Text.Text() });
                    break;
                }

                values[field.Id] = std::move(value);
            }

            std::vector<uint8_t> payload{};
            std::vector<ci::EncodeProblem> problems{};

            if (!ci::EncodeCapabilityInquiryMessage(m_catalog, *form.Message, header, values, payload, problems))
            {
                auto const& first = problems.front();
                auto const field = std::find_if(form.Message->Fields.begin(), form.Message->Fields.end(), [&](auto const& f) { return f.Id == first.FieldId; });
                auto const title = field == form.Message->Fields.end() ? first.FieldId : FieldTitle(*field);

                switch (first.Kind)
                {
                case ci::EncodeProblemKind::DeviceIdNotAllowed: problem = res::GetString(L"CiFormDeviceIdNotAllowed"); break;
                case ci::EncodeProblemKind::ValueTooLarge: problem = res::FormatString(L"CiFormTooLargeFormat", title); break;
                case ci::EncodeProblemKind::WrongLength: problem = res::FormatString(L"CiFormWrongLengthFormat", title); break;
                case ci::EncodeProblemKind::NotSevenBit: problem = res::GetString(L"CiFormNotSevenBit"); break;
                default: problem = res::FormatString(L"CiFormMissingFormat", title); break;
                }
            }

            if (problem.empty() && maximum > 0 && payload.size() + 2 > maximum)
            {
                problem = res::FormatString(L"CiFormTooLongFormat", static_cast<int32_t>(payload.size() + 2), static_cast<int32_t>(maximum));
            }

            payloads.push_back(std::move(payload));
            return problem.empty();
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to build the message.")

        problem = res::GetString(L"CiFormCannotBuild");
        return false;
    }

    void CiPage::UpdateFormPreview() noexcept
    {
        try
        {
            if (!m_form || m_form->Preview == nullptr)
            {
                return;
            }

            std::vector<std::vector<uint8_t>> payloads{};
            std::wstring problem{};
            bool const ok = BuildFormPayloads(payloads, problem);

            std::wstring preview{};
            size_t total{ 0 };

            for (auto const& payload : payloads)
            {
                std::vector<uint8_t> bytes{ 0xF0 };
                bytes.insert(bytes.end(), payload.begin(), payload.end());
                bytes.push_back(0xF7);
                total += bytes.size();

                auto text = ci::HexBytes(bytes);

                if (text.size() > 1200)
                {
                    text = text.substr(0, 1200) + L" \u2026";
                }

                preview += (preview.empty() ? L"" : L"\n\n") + text;
            }

            m_form->LastPayloads = payloads;
            m_form->Preview.Text(winrt::hstring{ preview });

            if (m_form->RequestIdText != nullptr)
            {
                m_form->RequestIdText.Text(res::FormatString(L"CiFormRequestIdFormat", static_cast<int32_t>(m_form->RequestId)));
            }
            m_form->Problem.Text(ok ? (payloads.size() == 1 ? res::FormatString(L"CiFormSizeOneFormat", static_cast<int32_t>(total)) : res::FormatString(L"CiFormSizeFormat", static_cast<int32_t>(total), static_cast<int32_t>(payloads.size()))) : winrt::hstring{ problem });
            m_form->Problem.Foreground(::midiapp::ThemeBrushes::Current().Get(ok ? L"TextFillColorSecondaryBrush" : L"SystemFillColorCriticalBrush"));
            m_form->Send.IsEnabled(ok && !m_viewingFile);
            m_form->Edit.IsEnabled(!payloads.empty());
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to update the preview.")
    }

    void CiPage::SendForm() noexcept
    {
        try
        {
            std::vector<std::vector<uint8_t>> payloads{};
            std::wstring problem{};

            if (m_viewingFile || !BuildFormPayloads(payloads, problem))
            {
                UpdateFormPreview();
                return;
            }

            auto const isPropertyExchange = m_form->IsPropertyExchange;
            auto const rowsBefore = m_conversation->Rows().size();

            for (auto const& payload : payloads)
            {
                if (!SendPayload(payload))
                {
                    m_form->Problem.Text(res::GetString(L"CiFormSendFailed"));
                    m_form->Problem.Foreground(::midiapp::ThemeBrushes::Current().Get(L"SystemFillColorCriticalBrush"));
                    return;
                }
            }

            if (isPropertyExchange)
            {
                NextRequestId();
            }

            // show what was just sent
            if (m_conversation->Rows().size() > rowsBefore)
            {
                auto const row = static_cast<uint32_t>(rowsBefore + 1);

                if (row <= m_rowItems.size() && m_rowItems[row - 1] != nullptr)
                {
                    m_controls.ConversationList.SelectedItem(m_rowItems[row - 1]);
                }
            }
        }
        MIDI_EXPLORER_CATCH_AND_LOG(L"Unable to send the request.")
    }
}

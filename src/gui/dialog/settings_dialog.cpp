// settings_dialog.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2020 Leigh Johnston.  All Rights Reserved.
  
  This program is free software: you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
  
  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
  
  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <neogfx/neogfx.hpp>

#include <neolib/core/scoped.hpp>
#include <neolib/core/i_enum.hpp>

#include <neogfx/app/i_app.hpp>
#include <neogfx/gui/widget/item_presentation_model.hpp>
#include <neogfx/gui/dialog/settings_dialog.hpp>
#include <cctype>
#include <limits>
#include <neogfx/gui/layout/grid_layout.hpp>
#include <neogfx/gui/widget/line_edit.hpp>
#include <neogfx/gui/widget/push_button.hpp>
#include <neogfx/app/file_dialog.hpp>
#include <neogfx/gui/widget/check_box.hpp>
#include <neogfx/gui/widget/drop_list.hpp>
#include <neogfx/gui/widget/slider_box.hpp>
#include <neogfx/gui/widget/color_widget.hpp>
#include <neogfx/gui/widget/gradient_widget.hpp>
#include <neogfx/gui/widget/font_widget.hpp>

namespace neogfx
{
    template <typename Base>
    struct setting_widget : public Base
    {
        typedef Base base_type;

        neolib::i_setting& setting;
        bool updating = false;

        template <typename... Args>
        setting_widget(neolib::i_setting& aSetting, Args&&... aArgs) : 
            base_type{ std::forward<Args>(aArgs)... }, setting{ aSetting }
        {
            base_type::set_id("setting::"_s + aSetting.key());
        }
    };

    template <typename T>
    struct create_slider_box
    {
        ref_ptr<i_widget> operator()(neolib::i_setting& aSetting, i_layout& aLayout, sink& aSink)
        {
            auto settingWidget = make_ref<setting_widget<basic_slider_box<T>>>(aSetting, aLayout);
            // an unconstrained setting gets its type's full range (a spin box's own default range is [0, 0])
            settingWidget->set_minimum(aSetting.constraints().has_minimum_value() ? 
                aSetting.constraints().minimum_value<T>() : std::numeric_limits<T>::lowest());
            settingWidget->set_maximum(aSetting.constraints().has_maximum_value() ? 
                aSetting.constraints().maximum_value<T>() : std::numeric_limits<T>::max());
            if (aSetting.constraints().has_step_value())
                settingWidget->set_step(aSetting.constraints().step_value<T>());
            else
            {
                settingWidget->slider().hide();
                settingWidget->spin_box().hide_arrows();
            }
            settingWidget->set_value(aSetting.value().get<T>());
            aSink += settingWidget->value_changed([&, settingWidget]()
            {
                if (!settingWidget->updating)
                    aSetting.set_value(settingWidget->value());
            });
            aSink += aSetting.changing([&, settingWidget]()
            {
                neolib::scoped_flag sf{ settingWidget->updating };
                settingWidget->set_value(aSetting.value<T>(true));
            });
            aSink += aSetting.changed([&, settingWidget]()
            {
                neolib::scoped_flag sf{ settingWidget->updating };
                settingWidget->set_value(aSetting.value<T>(true));
            });
            return settingWidget;
        }
    };

    class default_setting_widget_factory : public reference_counted<i_setting_widget_factory>
    {
    public:
        typedef i_setting_widget_factory abstract_type;
    public:
        default_setting_widget_factory(neolib::i_settings const& aSettings, ref_ptr<i_setting_widget_factory> aUserFactory) :
            iSettings{ aSettings },
            iUserFactory{ aUserFactory }
        {
        }
    public:
        void create_widget(neolib::i_setting& aSetting, i_layout& aLayout, i_string const& aFormat, sink& aSink, i_ref_ptr<i_widget>& aResult) const override
        {
            ref_ptr<i_widget> result;
            if (iUserFactory)
                result = iUserFactory->create_widget(aSetting, aLayout, aFormat, aSink);
            if (!result)
            {
                switch (aSetting.value().type())
                {
                case neolib::setting_type::Boolean:
                    {
                        auto settingWidget = make_ref<setting_widget<check_box>>(aSetting, aLayout, aFormat);
                        settingWidget->set_checked(aSetting.value().get<bool>());
                        aSink += settingWidget->Checked([&, settingWidget]()
                        {
                            if (!settingWidget->updating)
                                aSetting.set_value(true);
                        });
                        aSink += settingWidget->Unchecked([&, settingWidget]()
                        {
                            if (!settingWidget->updating)
                                aSetting.set_value(false);
                        });
                        aSink += aSetting.changing([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->set_checked(aSetting.value<bool>(true));
                        });
                        aSink += aSetting.changed([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->set_checked(aSetting.value<bool>(true));
                        });
                        result = settingWidget;
                    }
                    break;
                case neolib::setting_type::Int8:
                    result = create_slider_box<std::int8_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Int16:
                    result = create_slider_box<int16_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Int32:
                    result = create_slider_box<std::int32_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Int64:
                    result = create_slider_box<std::int64_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Uint8:
                    result = create_slider_box<std::uint8_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Uint16:
                    result = create_slider_box<std::uint16_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Uint32:
                    result = create_slider_box<std::uint32_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Uint64:
                    result = create_slider_box<std::uint64_t>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Float32:
                    result = create_slider_box<float>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::Float64:
                    result = create_slider_box<double>{}(aSetting, aLayout, aSink);
                    break;
                case neolib::setting_type::String:
                    {
                        auto settingWidget = make_ref<setting_widget<line_edit>>(aSetting, aLayout);
                        settingWidget->set_text(aSetting.value().get<string>());
                        settingWidget->cursor().set_position(0u);
                        aSink += settingWidget->TextChanged([&, settingWidget]()
                            {
                                if (!settingWidget->updating)
                                {
                                    neolib::scoped_flag sf{ settingWidget->updating };
                                    aSetting.set_value(settingWidget->text());
                                }
                            });
                        aSink += aSetting.changing([&, settingWidget]()
                            {
                                if (!settingWidget->updating)
                                {
                                    neolib::scoped_flag sf{ settingWidget->updating };
                                    settingWidget->set_text(aSetting.value<string>(true));
                                    settingWidget->cursor().set_position(0u);
                                }
                            });
                        aSink += aSetting.changed([&, settingWidget]()
                            {
                                if (!settingWidget->updating)
                                {
                                    neolib::scoped_flag sf{ settingWidget->updating };
                                    settingWidget->set_text(aSetting.value<string>(true));
                                    settingWidget->cursor().set_position(0u);
                                }
                            });
                        if (!aFormat.empty())
                            settingWidget->set_size_hint(size_hint{ aFormat });
                        result = settingWidget;
                    }                    
                    break;
                case neolib::setting_type::Enum:
                    {
                        auto settingWidget = make_ref<setting_widget<drop_list>>(aSetting, aLayout);
                        auto const& e = aSetting.value().get<neolib::i_enum>();
                        auto enumModel = make_ref<basic_item_model<neolib::i_enum::underlying_type>>();
                        for (auto& ee : e.enumerators())
                            enumModel->insert_item(enumModel->end(), ee.first(), iSettings.friendly_text(aSetting, ee.second()));
                        settingWidget->set_model(enumModel);
                        auto enumPresentationModel = make_ref<default_drop_list_presentation_model<basic_item_model<neolib::i_enum::underlying_type>>>(*settingWidget);
                        settingWidget->set_presentation_model(enumPresentationModel);
                        aSink += settingWidget->selection_changed([&, settingWidget, enumModel](const optional_item_model_index& aCurrentIndex)
                        {
                            if (!settingWidget->updating)
                                aSetting.set_value(enumModel->item(*aCurrentIndex));
                        });
                        auto update_widget = [&, settingWidget, enumModel]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            auto const modelIndex = enumModel->find_item(aSetting.value(true).get<neolib::i_enum>().value());
                            settingWidget->selection_model().set_current_index(settingWidget->presentation_model().from_item_model_index(modelIndex));
                            settingWidget->accept_selection();
                        };
                        aSink += aSetting.changing(update_widget);
                        aSink += aSetting.changed(update_widget);
                        update_widget();
                        result = settingWidget;
                    }
                    break;
                case neolib::setting_type::Custom:
                    if (aSetting.value().type_name() == "neogfx::color")
                    {
                        auto settingWidget = make_ref<setting_widget<color_widget>>(aSetting, aLayout, aSetting.value().get<color>());
                        aSink += settingWidget->ColorChanged([&, settingWidget]()
                        {
                            if (!settingWidget->updating)
                                aSetting.set_value(settingWidget->color());
                        });
                        aSink += aSetting.changing([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->set_color(aSetting.value<color>(true));
                        });
                        aSink += aSetting.changed([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->set_color(aSetting.value<color>(true));
                        });
                        result = settingWidget;
                    }
                    else if (aSetting.value().type_name() == "std::filesystem::path")
                    {
                        // a text field then a "Browse..." button
                        auto settingWidget = make_ref<setting_widget<line_edit>>(aSetting, aLayout);
                        auto const update_text = [&, settingWidget]()
                            {
                                settingWidget->set_text(string{ neolib::path_to_utf8(aSetting.value<std::filesystem::path>(true)) });
                                settingWidget->cursor().set_position(0u);
                            };
                        update_text();
                        aSink += settingWidget->TextChanged([&, settingWidget]()
                            {
                                if (!settingWidget->updating)
                                {
                                    neolib::scoped_flag sf{ settingWidget->updating };
                                    aSetting.set_value(neolib::utf8_to_path(settingWidget->text().to_std_string()));
                                }
                            });
                        aSink += aSetting.changing([&, settingWidget, update_text]()
                            {
                                if (!settingWidget->updating)
                                {
                                    neolib::scoped_flag sf{ settingWidget->updating };
                                    update_text();
                                }
                            });
                        aSink += aSetting.changed([&, settingWidget, update_text]()
                            {
                                if (!settingWidget->updating)
                                {
                                    neolib::scoped_flag sf{ settingWidget->updating };
                                    update_text();
                                }
                            });
                        if (!aFormat.empty())
                            settingWidget->set_size_hint(size_hint{ aFormat });
                        auto browse = make_ref<push_button>("Browse..."_t);
                        aLayout.add(browse);
                        aSink += browse->Clicked([&, settingWidget]()
                            {
                                auto const& current = aSetting.value<std::filesystem::path>(true);
                                // (a resource (e.g. ":/app/sound.wav") isn't somewhere to start looking from)
                                auto const chosen = open_file_dialog(*settingWidget, file_dialog_spec{ {}, 
                                    current.empty() || neolib::path_to_utf8(current).front() == ':' ? optional_file_path{} : optional_file_path{ neolib::path_to_utf8(current) } });
                                if (chosen && !chosen->empty())
                                    aSetting.set_value(neolib::utf8_to_path(chosen->front()));
                            });
                        result = settingWidget;
                    }
                    else if (aSetting.value().type_name() == "neogfx::gradient")
                    {
                        auto settingWidget = make_ref<setting_widget<gradient_widget>>(aSetting, aLayout, aSetting.value().get<unique_gradient>());
                        settingWidget->set_size_policy(size_constraint::Minimum, size_constraint::Minimum);
                        aSink += settingWidget->GradientChanged([&, settingWidget]()
                        {
                            if (!settingWidget->updating)
                                aSetting.set_value(unique_gradient{ settingWidget->gradient() });
                        });
                        aSink += aSetting.changing([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->set_gradient(unique_gradient{ aSetting.value<unique_gradient>(true) });
                        });
                        aSink += aSetting.changed([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->set_gradient(unique_gradient{ aSetting.value<unique_gradient>(true) });
                        });
                        result = settingWidget;
                    }
                    else if (aSetting.value().type_name() == "neogfx::font")
                    {
                        auto settingWidget = make_ref<setting_widget<font_widget>>(aSetting, aLayout, font{ aSetting.value().get<font_info>() });
                        settingWidget->set_size_policy(size_constraint::Minimum, size_constraint::Minimum);
                        aSink += settingWidget->SelectionChanged([&, settingWidget]()
                        {
                            if (!settingWidget->updating)
                                aSetting.set_value(settingWidget->selected_font().info());
                        });
                        aSink += aSetting.changing([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->select_font(aSetting.value<font_info>(true));
                        });
                        aSink += aSetting.changed([&, settingWidget]()
                        {
                            neolib::scoped_flag sf{ settingWidget->updating };
                            settingWidget->select_font(aSetting.value<font_info>(true));
                        });
                        result = settingWidget;
                    }
                    else if (aSetting.value().type_name() == "neogfx::extended_font")
                    {
                        auto settingWidget = make_ref<setting_widget<font_widget>>(aSetting, aLayout, 
                            font{ aSetting.value().get<extended_font>().first() }, aSetting.value().get<extended_font>().second());
                        settingWidget->set_size_policy(size_constraint::Minimum, size_constraint::Minimum);
                        aSink += settingWidget->SelectionChanged([&, settingWidget]()
                            {
                                if (!settingWidget->updating)
                                    aSetting.set_value(extended_font{ settingWidget->selected_font().info(), settingWidget->selected_format()});
                            });
                        aSink += aSetting.changing([&, settingWidget]()
                            {
                                neolib::scoped_flag sf{ settingWidget->updating };
                                settingWidget->select_font(aSetting.value<extended_font>(true).first());
                                settingWidget->select_format(aSetting.value<extended_font>(true).second());
                            });
                        aSink += aSetting.changed([&, settingWidget]()
                            {
                                neolib::scoped_flag sf{ settingWidget->updating };
                                settingWidget->select_font(aSetting.value<extended_font>(true).first());
                                settingWidget->select_format(aSetting.value<extended_font>(true).second());
                            });
                        result = settingWidget;
                    }
                    break;
                default:
                    break;
                }
            }
            if (!result)
                throw unsupported_setting_type();
            aResult = result;
        }
    private:
        neolib::i_settings const& iSettings;
        ref_ptr<i_setting_widget_factory> iUserFactory;
    };

    settings_dialog::settings_dialog(neolib::i_settings& aSettings, ref_ptr<i_setting_widget_factory> aWidgetFactory, ref_ptr<i_setting_icons> aIcons, 
        std::set<std::string> const& aGridGroups) :
        dialog{ "Settings", window_style::DefaultDialog },
        iSettings{ aSettings },
        iWidgetFactory{ make_ref<default_setting_widget_factory>(aSettings, aWidgetFactory) },
        iIcons{ aIcons },
        iGridGroups{ aGridGroups },
        iLayout{ client_layout() },
        iTree{ iLayout },
        iDetails{ iLayout },
        iDetailLayout{ iDetails },
        iBackground{ aIcons != nullptr ? texture{ aIcons->default_icon() } : texture{ image{ ":/neogfx/resources/images/settings.svg" } } }
    {
        init();
    }

    settings_dialog::settings_dialog(i_widget& aParent, neolib::i_settings& aSettings, ref_ptr<i_setting_widget_factory> aWidgetFactory, ref_ptr<i_setting_icons> aIcons, 
        std::set<std::string> const& aGridGroups) :
        dialog{ aParent, "Settings", window_style::DefaultDialog },
        iSettings{ aSettings },
        iWidgetFactory{ make_ref<default_setting_widget_factory>(aSettings, aWidgetFactory) },
        iIcons{ aIcons },
        iGridGroups{ aGridGroups },
        iLayout{ client_layout() },
        iTree{ iLayout },
        iDetails{ iLayout },
        iDetailLayout{ iDetails },
        iBackground{ aIcons != nullptr ? texture{ aIcons->default_icon()  } : texture{ image{ ":/neogfx/resources/images/settings.svg" } } }
    {
        init();
    }

    settings_dialog::~settings_dialog()
    {
    }

    typedef ref_ptr<neolib::vector<ref_ptr<i_widget>>> setting_group_widget_list;
    typedef basic_item_tree_model<setting_group_widget_list> settings_tree_item_model;
    class settings_tree_presentation_model : public basic_item_presentation_model<settings_tree_item_model>
    {
    public:
        settings_tree_presentation_model(ref_ptr<i_setting_icons> aIcons) :
            iIcons{ aIcons },
            iDefaultIcon{ image{ ":/neogfx/resources/images/settings.svg" } }
        {
        }
    public:
        optional_font cell_font(item_presentation_model_index const& aIndex) const override
        {
            if (!item_model().has_parent(to_item_model_index(aIndex)))
                return default_font().with_style(font_style::Bold);
            return default_font().with_size(service<i_app>().current_style().font().size());
        }
        optional_texture cell_image(item_presentation_model_index const& aIndex) const override
        {
            if (iIcons == nullptr)
                return iDefaultIcon;
            return iIcons->default_icon();
        }
        optional_size cell_image_size(item_presentation_model_index const& aIndex) const override
        {
            if (!item_model().has_parent(to_item_model_index(aIndex)))
                return size{ 32.0_dip, 32.0_dip };
            return size{ 16.0_dip, 16.0_dip };
        }
    private:
        ref_ptr<i_setting_icons> iIcons;
        texture iDefaultIcon;
    };

    class setting_group_widget : public widget<>
    {
    public:
        setting_group_widget(std::string const& aTitle, bool aSubgroup = false) :
            iLayout{ *this },
            iTitle{ iLayout, translate(aTitle) }
        {
            set_padding({});
            set_size_policy(size_constraint::Expanding, size_constraint::Minimum);
            iLayout.set_padding({});
            auto reset_font = [&, aSubgroup]()
            {
                iTitle.text_widget().set_font(
                    service<i_app>().current_style().font().with_size(service<i_app>().current_style().font().size() * (aSubgroup ? 1.125 : 1.25)).with_underline(true));
            };
            iSink += service<i_app>().current_style_changed([this, reset_font](style_aspect aAspect)
            {
                if ((aAspect & style_aspect::Font) == style_aspect::Font)
                    reset_font();
            });
            reset_font();
        }
    public:
        vertical_layout iLayout;
        label iTitle;
        sink iSink;
    };

    void settings_dialog::update_array_rows(std::string const& aArrayKey)
    {
        auto const count = iSettings.setting(string{ aArrayKey + "_count" }).value<std::uint32_t>(true);
        auto& rows = iArrayRows[aArrayKey];
        if (rows.size() < count)
        {
            // rows for elements that have none yet: neolib registers elements (in element, then field, order) as the 
            // count grows, including for a pending count
            auto const firstNewIndex = rows.size();
            std::vector<neolib::i_setting*> newElementSettings;
            for (auto const& setting : iSettings.all_settings_ordered())
            {
                string key;
                std::uint32_t index = 0u;
                std::uint32_t field = 0u;
                string title;
                if (iSettings.setting_array_element(*setting, key, index, field, title) && key.to_std_string() == aArrayKey && 
                    index >= firstNewIndex && index < count)
                    newElementSettings.push_back(&*setting);
            }
            for (auto* setting : newElementSettings)
                iAddSettingWidget(*setting);
        }
        for (std::size_t rowIndex = 0u; rowIndex < rows.size(); ++rowIndex)
        {
            bool const visible = rowIndex < count;
            auto& row = rows[rowIndex];
            if (row.title != nullptr)
                row.title->show(visible);
            for (auto* widget : row.widgets)
                widget->show(visible);
            for (auto* cell : row.cells)
            {
                cell->enable(visible);
                for (layout_item_index itemIndex = 0u; itemIndex < cell->count(); ++itemIndex)
                    if (cell->item_at(itemIndex).is_widget())
                        cell->item_at(itemIndex).as_widget().show(visible);
            }
        }
    }

    void settings_dialog::init()
    {
        set_minimum_size(size{ 700_dip, 446_dip });
        iLayout.set_size_policy(size_constraint::Expanding);
        iTree.set_weight(size{ 1.0, 1.0 });
        iDetails.set_minimum_size(size{});
        iDetails.set_size_policy(size_constraint::Expanding);
        iDetails.set_weight(size{ 2.0, 1.0 });
        iDetailLayout.set_size_policy(size_constraint::Expanding);

        auto treeModel = make_ref<settings_tree_item_model>();
        auto treePresentationModel = make_ref<settings_tree_presentation_model>(iIcons);
        iTree.set_model(treeModel);
        iTree.set_presentation_model(treePresentationModel);

        button_box().add_button(standard_button::RestoreDefaults, button_role::Action, "Restore Default"_t);

        auto update_restore_default = [this]()
        {
            button_box().button(standard_button::RestoreDefaults).enable(iFocusedTextSetting != nullptr &&
                iFocusedTextSetting->default_value().is_set() && iFocusedTextSetting->value(true) != iFocusedTextSetting->default_value());
        };
        update_restore_default();

        auto track_text_setting = [this, update_restore_default](neolib::i_setting& aSetting, ref_ptr<i_widget> const& aWidget)
        {
            if (aWidget && (aSetting.value().type() == neolib::setting_type::String || aSetting.value().type_name() == "std::filesystem::path"))
                iSink += aWidget->focus_event([this, &aSetting, update_restore_default](neogfx::focus_event aEvent, focus_reason)
                {
                    if (aEvent == neogfx::focus_event::FocusGained)
                        iFocusedTextSetting = &aSetting;
                    else if (iFocusedTextSetting == &aSetting)
                        iFocusedTextSetting = nullptr;
                    update_restore_default();
                });
        };

        for (auto const& category : iSettings.all_categories())
        {
            auto c = treeModel->insert_item(treeModel->send(), make_ref<setting_group_widget_list::element_type>(), category.second());
            auto existingGroups = iSettings.all_groups().find(category.first());
            if (existingGroups != iSettings.all_groups().end())
                for (auto const& group : existingGroups->second())
                {
                    auto g = treeModel->append_item(c, make_ref<setting_group_widget_list::element_type>(), group.second());
                    auto settingGroupWidget = make_ref<setting_group_widget>(group.second().to_std_string());
                    iDetailLayout.add(settingGroupWidget);
                    treeModel->item(c)->push_back(settingGroupWidget);
                    treeModel->item(g)->push_back(settingGroupWidget);
                    iGroupWidgets[group.first().to_std_string()] = &*settingGroupWidget;
                    auto existingSubgroups = iSettings.all_subgroups().find(group.first());
                    if (existingSubgroups != iSettings.all_subgroups().end())
                        for (auto const& subgroup : existingSubgroups->second())
                        {
                            auto s = treeModel->append_item(g, make_ref<setting_group_widget_list::element_type>(), subgroup.second());
                            auto settingSubgroupWidget = make_ref<setting_group_widget>(subgroup.second().to_std_string(), true);
                            iDetailLayout.add(settingSubgroupWidget);
                            treeModel->item(c)->push_back(settingSubgroupWidget);
                            treeModel->item(g)->push_back(settingSubgroupWidget);
                            treeModel->item(s)->push_back(settingSubgroupWidget);
                            iGroupWidgets[subgroup.first().to_std_string()] = &*settingSubgroupWidget;
                        }
                }
        }

        // a setting's widgets; kept, as settings array rows are added after init() (when the array grows)
        iAddSettingWidget = [this, track_text_setting](neolib::i_setting& aSetting)
        {
            neolib::i_setting* const setting = &aSetting;
            if (setting->format().empty())
                return;
            thread_local std::vector<std::string> keyBits;
            keyBits.clear();
            keyBits = neolib::tokens(setting->key().to_std_string(), "."s);
            // category.group.subgroup.setting or category.group.setting
            auto groupWidget = iGroupWidgets.end();
            if (keyBits.size() >= 4u)
                groupWidget = iGroupWidgets.find(keyBits[0] + "." + keyBits[1] + "." + keyBits[2]);
            if (groupWidget == iGroupWidgets.end())
            {
                keyBits.resize(2);
                groupWidget = iGroupWidgets.find(keyBits[0] + "." + keyBits[1]);
            }
            if (groupWidget == iGroupWidgets.end())
                return;

            // grid groups: each setting takes a row: a label cell (its leading label) and, to its right, a cell for everything else;
            // setting array elements go in a table (itself in a row of a grid group): a header row of field titles (the fields'
            // leading labels) then a row per element: the element's title and a cell per field
            // (cells are added in order, left to right within each row: grid_layout loses cells when an out of order add has 
            // to replace the spacer it filled a gap with)
            std::string format = setting->format().to_std_string();
            auto take_leading_label = [&]() -> std::string
            {
                if (setting->constraints().optional()) // an optional setting's label is its check box
                    return {};
                auto labelEnd = format.find('%');
                while (labelEnd != std::string::npos && labelEnd + 1 < format.size() && format[labelEnd + 1] == '%')
                    labelEnd = format.find('%', labelEnd + 2);
                std::string leadingLabel = format.substr(0, labelEnd);
                format.erase(0, leadingLabel.size());
                for (auto escaped = leadingLabel.find("%%"); escaped != std::string::npos; escaped = leadingLabel.find("%%", escaped + 1))
                    leadingLabel.erase(escaped, 1);
                return leadingLabel;
            };
            auto group_grid = [&]() -> std::pair<grid_layout*, std::uint32_t>&
            {
                auto& groupGrid = iGroupGrids[groupWidget->first];
                if (groupGrid.first == nullptr)
                {
                    groupGrid.first = &groupWidget->second->layout().emplace<grid_layout>(alignment::Left | alignment::VCenter);
                    groupGrid.first->set_padding({});
                }
                return groupGrid;
            };
            string arrayKey;
            std::uint32_t arrayIndex = 0u;
            std::uint32_t arrayField = 0u;
            string elementTitle;
            grid_layout* grid = nullptr;
            std::uint32_t gridRow = 0u;
            std::uint32_t gridWidgetColumn = 1u;
            array_row* arrayRow = nullptr;
            if (iSettings.setting_array_element(*setting, arrayKey, arrayIndex, arrayField, elementTitle))
            {
                auto const key = arrayKey.to_std_string();
                // elements up to the array's pending count (the dialog edits pending changes)
                if (arrayIndex >= iSettings.setting(string{ key + "_count" }).value<std::uint32_t>(true))
                    return;
                auto& table = iArrayTables[key];
                if (table == nullptr)
                {
                    auto& countSetting = iSettings.setting(string{ key + "_count" });
                    iSink += countSetting.changing([this, key]() { update_array_rows(key); });
                    iSink += countSetting.changed([this, key]() { update_array_rows(key); });
                    auto newTable = make_ref<grid_layout>(alignment::Left | alignment::VCenter);
                    newTable->set_padding({});
                    if (iGridGroups.contains(groupWidget->first))
                    {
                        auto& groupGrid = group_grid();
                        auto const row = groupGrid.second++;
                        groupGrid.first->add_item_at_position(row, 0u, make_ref<label>(translate(std::string{})));
                        groupGrid.first->add_item_at_position(row, 1u, newTable);
                    }
                    else
                        groupWidget->second->layout().add(newTable);
                    newTable->add_item_at_position(0u, 0u, make_ref<label>(translate(std::string{})));
                    table = &*newTable;
                }
                grid = table;
                gridRow = arrayIndex + 1u;
                gridWidgetColumn = arrayField + 1u;
                auto fieldTitle = take_leading_label();
                // (without a trailing colon: ASCII or (e.g. Chinese) fullwidth (U+FF1A))
                while (!fieldTitle.empty())
                {
                    if (fieldTitle.back() == ':' || std::isspace(static_cast<unsigned char>(fieldTitle.back())))
                        fieldTitle.pop_back();
                    else if (fieldTitle.ends_with("\xEF\xBC\x9A"))
                        fieldTitle.resize(fieldTitle.size() - 3u);
                    else
                        break;
                }
                if (arrayIndex == 0u)
                    grid->add_item_at_position(0u, gridWidgetColumn, make_ref<label>(translate(fieldTitle)));
                auto& rows = iArrayRows[key];
                if (rows.size() <= arrayIndex)
                    rows.resize(arrayIndex + 1u);
                arrayRow = &rows[arrayIndex];
                if (arrayField == 0u)
                {
                    auto title = make_ref<label>(translate(elementTitle.to_std_string()));
                    grid->add_item_at_position(gridRow, 0u, title);
                    arrayRow->title = &*title;
                }
            }
            else if (iGridGroups.contains(groupWidget->first))
            {
                auto& groupGrid = group_grid();
                grid = groupGrid.first;
                gridRow = groupGrid.second++;
                grid->add_item_at_position(gridRow, 0u, make_ref<label>(translate(take_leading_label())));
            }

            i_layout* itemLayout = nullptr;
            auto new_layout = [&]()
            {
                if (grid != nullptr)
                {
                    if (itemLayout != nullptr)
                        return; // a grid cell holds a single line
                    auto cellLayout = make_ref<horizontal_layout>();
                    grid->add_item_at_position(gridRow, gridWidgetColumn, cellLayout);
                    itemLayout = &*cellLayout;
                    if (arrayRow != nullptr)
                        arrayRow->cells.push_back(itemLayout);
                }
                else
                {
                    if (itemLayout != nullptr)
                        itemLayout->add_spacer();
                    itemLayout = &groupWidget->second->layout().add<horizontal_layout>();
                }
                itemLayout->set_padding({});
                itemLayout->set_size_policy(size_constraint::Minimum, size_constraint::Minimum);
            };
            
            new_layout();
            
            std::string nextLabel;
            std::optional<std::string> nextArgument;

            auto emit_label = [&]()
            {
                if (!nextLabel.empty())
                {
                    itemLayout->add(make_ref<label>(translate(nextLabel)));
                    nextLabel.clear();
                }
            };

            auto emit_optional_check_box = [&]()
            {
                if (!nextLabel.empty())
                {
                    auto& optionalCheckBox = itemLayout->add(make_ref<check_box>(translate(nextLabel)));
                    // (setting by value: it's local to this call and the handlers outlive it)
                    iSink += optionalCheckBox.Checked([setting]()
                    { 
                        if (setting->is_default(true))
                            setting->set_value(setting->default_value()); 
                    });
                    iSink += optionalCheckBox.Unchecked([setting]()
                    { 
                        setting->clear(); 
                    });
                    auto update_check_box = [&optionalCheckBox, setting]()
                    {
                        optionalCheckBox.set_checked(!setting->is_default(true));
                    };
                    iSink += setting->changing(update_check_box);
                    iSink += setting->changed(update_check_box);
                    update_check_box();
                    nextLabel.clear();
                }
            };

            for (auto ch : format)
            {
                switch (ch)
                {
                case '%':
                    if (!nextArgument)
                        nextArgument.emplace();
                    else if (nextArgument->empty())
                    {
                        nextLabel += ch;
                        nextArgument = {};
                    }
                    else
                    {
                        thread_local std::vector<std::string> bits;
                        bits.clear();
                        bits = neolib::tokens(*nextArgument, ":"s);
                        if (bits.size() == 1 && bits[0][0] == '?')
                            track_text_setting(*setting, iWidgetFactory->create_widget(*setting, *itemLayout, string{ bits[0].substr(1) }, iSink));
                        else if (bits.size() == 2 && bits[1][0] == '?')
                        {
                            auto existing = iSettings.all_settings().find(string{ bits[0] });
                            if (existing != iSettings.all_settings().end())
                                track_text_setting(*existing->second(), iWidgetFactory->create_widget(*existing->second(), *itemLayout, string{ bits[1].substr(1) }, iSink));
                        }
                        nextArgument = {};
                    }
                    break;
                case '\t':
                    emit_label();
                    break;
                case '\n':
                    emit_label();
                    new_layout();
                    break;
                default:
                    if (nextArgument)
                    {
                        if (setting->constraints().optional())
                            emit_optional_check_box();
                        else
                            emit_label();
                        *nextArgument += ch;
                    }
                    else
                        nextLabel += ch;
                    break;
                }
            }
            emit_label();
            if (grid == nullptr && itemLayout != nullptr)
                itemLayout->add_spacer();
            // a table cell holding a single widget: the widget goes in the table itself, as the column's heading does, so 
            // the two are aligned (the cell's layout was only needed to create it)
            if (arrayRow != nullptr && itemLayout != nullptr && itemLayout->count() == 1u && itemLayout->item_at(0u).is_widget())
            {
                ref_ptr<i_widget> cellWidget{ &itemLayout->item_at(0u).as_widget() };
                itemLayout->remove_at(0u);
                // no expanding (e.g. a check box expands for its text) as the cell's layout didn't: its size policy was Minimum
                cellWidget->set_size_policy(size_constraint::Minimum, size_constraint::Minimum);
                arrayRow->cells.pop_back(); // the cell's layout is replaced by the widget
                grid->add_item_at_position(gridRow, gridWidgetColumn, cellWidget);
                arrayRow->widgets.push_back(&*cellWidget);
            }
        };
        for (auto const& setting : iSettings.all_settings_ordered())
            iAddSettingWidget(*setting);

        iDetailLayout.add_spacer();

        auto updateTreeFont = [=]()
        {
            treePresentationModel->set_default_font(service<i_app>().current_style().font().with_size(14));
        };
        iSink += service<i_app>().current_style_changed([=](style_aspect aAspect)
        {
            if ((aAspect & (style_aspect::Font)) != style_aspect::None)
                updateTreeFont();
        });
        updateTreeFont();

        treePresentationModel->set_column_read_only(0);
        iTree.selection_model().set_mode(item_selection_mode::SingleSelection);
        auto update_details = [&, treeModel](const optional_item_presentation_model_index& aCurrentIndex, const optional_item_presentation_model_index& /* aPreviousIndex */)
        {
            for (auto c = treeModel->sbegin(); c != treeModel->send(); ++c)
                for (auto& w : *treeModel->item(c))
                    aCurrentIndex ? w->hide() : w->show();
            if (aCurrentIndex)
                for (auto& w : *treeModel->item(iTree.presentation_model().to_item_model_index(*aCurrentIndex)))
                    w->show();
            // start the newly shown details at the top: the previous details' scroll position doesn't apply to them
            iDetails.vertical_scrollbar().set_position(0.0);
            iDetails.horizontal_scrollbar().set_position(0.0);
        };
        iTree.selection_model().current_index_changed(update_details);
        update_details(iTree.selection_model().current_index_maybe(), {});

        button_box().add_button(standard_button::Ok);
        button_box().add_button(standard_button::Cancel);
        button_box().add_button(standard_button::Discard);
        button_box().add_button(standard_button::Apply);

        TryAccept([&](bool& aCanAccept, bool)
        {
            aCanAccept = iSettings.modified();
        });

        auto update_buttons = [&]()
        {
            // not iSettings.modified(): that also reports applied-but-unsaved changes, which is the case 
            // while apply_changes() is still notifying setting_changed
            bool const hasPendingChanges = std::any_of(iSettings.all_settings().begin(), iSettings.all_settings().end(),
                [](auto const& aSetting) { return aSetting.second()->modified(); });
            if (hasPendingChanges)
            {
                button_box().enable_role(button_role::Apply);
                button_box().enable_role(button_role::Destructive);
            }
            else
            {
                button_box().disable_role(button_role::Apply);
                button_box().disable_role(button_role::Destructive);
            }
        };
        update_buttons();

        iSink += iSettings.setting_changing([update_buttons, update_restore_default](const neolib::i_setting&)
        {
            update_buttons();
            update_restore_default();
        });

        iSink += iSettings.setting_changed([update_buttons, update_restore_default](const neolib::i_setting&)
        {
            update_buttons();
            update_restore_default();
        });

        HaveResult([&](dialog_result aResult)
        {
            switch (aResult)
            {
            case dialog_result::Accepted:
                iSettings.apply_changes();
                break;
            case dialog_result::Rejected:
                iSettings.discard_changes();
                break;
            }
        });

        button_box().Clicked([&](standard_button aButton)
        {
            switch (aButton)
            {
            case standard_button::Apply:
                iSettings.apply_changes();
                break;
            case standard_button::Discard:
                iSettings.discard_changes();
                break;
            case standard_button::RestoreDefaults:
                if (iFocusedTextSetting != nullptr)
                    iFocusedTextSetting->set_value(iFocusedTextSetting->default_value());
                break;
            }
        });

        center_on_parent();

        iTree.set_frame_style(frame_style::NoFrame);
        iDetails.set_frame_color();

        iDetails.Painting([&](i_graphics_context& aGc)
        {
            rect const candyRect{ iDetails.client_rect().bottom_right() - size{ 128.0_dip, 128.0_dip }, size{ 256.0_dip, 256.0_dip } };
            aGc.draw_texture(candyRect, iBackground, color::White.with_alpha(0.25));
        });

        auto update_colors = [&](style_aspect aspect)
        {
            if (aspect == style_aspect::Color)
            {
                iTree.set_background_color(service<i_app>().current_style().palette().color(color_role::Base)); // (as its rows' is, so that it's seen to be as tall as the details)
                iDetails.set_background_color(container_background_color());
                iDetails.set_frame_color(container_background_color().dark() ? color::Black : color::White);
            }
        };
        update_colors(style_aspect::Color);
        iSink += service<i_app>().current_style_changed(update_colors);

        set_ready_to_render(true);
    }
}
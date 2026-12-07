// i_layout_item.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2018, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#pragma once

#include <neogfx/neogfx.hpp>
#include <boost/unordered/unordered_flat_map.hpp>

#include <neogfx/core/i_property.hpp>
#include <neogfx/core/i_style_sheet.hpp>
#include <neogfx/app/i_app.hpp>
#include <neogfx/gui/layout/anchor.hpp>
#include <neogfx/gui/layout/anchorable.hpp>
#include <neogfx/gui/layout/i_geometry.hpp>
#include <neogfx/gui/layout/i_anchorable.hpp>

namespace neogfx
{
    class i_layout;
    class i_spacer;
    class i_widget;

    struct not_a_layout : std::logic_error { not_a_layout() : std::logic_error("neogfx::not_a_layout") {} };
    struct not_a_widget : std::logic_error { not_a_widget() : std::logic_error("neogfx::not_a_widget") {} };
    struct not_a_spacer : std::logic_error { not_a_spacer() : std::logic_error("neogfx::not_a_spacer") {} };
    struct no_parent_layout : std::logic_error { no_parent_layout() : std::logic_error("neogfx::no_parent_layout") {} };
    struct no_parent_layout_item : std::logic_error { no_parent_layout_item() : std::logic_error("neogfx::no_parent_layout_item") {} };
    struct no_parent_widget : std::logic_error { no_parent_widget() : std::logic_error("neogfx::no_parent_widget") {} };
    struct no_layout_manager : std::logic_error { no_layout_manager() : std::logic_error("neogfx::no_layout_manager") {} };
    struct layout_item_not_found : std::logic_error { layout_item_not_found() : std::logic_error{ "neogfx::layout_item_not_found" } {} };
    struct ancestor_layout_type_not_found : std::logic_error { ancestor_layout_type_not_found() : std::logic_error{ "neogfx::ancestor_layout_type_not_found" } {} };
    struct cannot_fix_weightings : std::logic_error { cannot_fix_weightings() : std::logic_error{ "neogfx::cannot_fix_weightings" } {} };
    struct no_style_sheet_value : std::logic_error { no_style_sheet_value() : std::logic_error{ "neogfx::no_style_sheet_value" } {} };

    class i_item_layout : public i_service
    {
    public:
        virtual std::uint32_t id() const = 0;
        virtual void increment_id() = 0;
        virtual bool& in_progress() = 0;
        virtual bool& querying_ideal_size() = 0;
    public:
        static uuid const& iid() { static uuid const sIid{ 0xd7e05b0f, 0xc4eb, 0x440a, 0x844e, { 0x35, 0x18, 0xc0, 0x48, 0xee, 0x53 } }; return sIid; }
    };

    inline std::uint32_t global_layout_id()
    {
        return service<i_item_layout>().id();
    }

    inline bool querying_ideal_size()
    {
        return service<i_item_layout>().querying_ideal_size();
    }

    enum class layout_item_category
    {
        Unspecified,
        Layout,
        Spacer,
        Widget
    };

    template <typename Arg, typename Result>
    struct layout_cache_entry
    {
        destroyed_flag itemDestroyed;
        std::optional<Arg> arg = {};
        std::optional<std::uint32_t> layoutId = {};
        Result result = {};
    };

    // the layout caches (thread locals) of this module and thread: emptied (empty_all) by the app before it unloads plugins, as
    // their entries' destroyed flags may belong to items made in plugins, whose control blocks, if released only when the caches 
    // are destroyed (at exit, after the plugins have been unloaded), would be released through code no longer loaded
    class layout_cache_base
    {
    public:
        layout_cache_base()
        {
            caches().push_back(this);
        }
        layout_cache_base(layout_cache_base const&) = delete;
        virtual ~layout_cache_base()
        {
            std::erase(caches(), this);
        }
    public:
        virtual void empty() = 0;
    public:
        static void empty_all()
        {
            for (auto* cache : caches())
                cache->empty();
        }
    private:
        // (constructed before the first cache, so destroyed after the last)
        static std::vector<layout_cache_base*>& caches()
        {
            thread_local std::vector<layout_cache_base*> tCaches;
            return tCaches;
        }
    };

    template <typename Key, typename Arg, typename Result>
    class layout_cache : public layout_cache_base
    {
    public:
        using value_type = layout_cache_entry<Arg, Result>;
        using return_type = std::pair<value_type&, bool>;
        using result_type = Result;
    private:
        using container_type = std::unordered_map<Key const*, value_type>;
    public:
        return_type entry(Key const& aKey, Arg const& aArg)
        {
            auto existing = iEntries.find(&aKey);

            if (existing != iEntries.end() && existing->second.itemDestroyed)
            {
                iEntries.erase(existing);
                existing = iEntries.end();
            }

            if (existing == iEntries.end())
                existing = iEntries.emplace(&aKey, value_type{ aKey }).first;

            auto& cacheEntry = existing->second;

            if (cacheEntry.arg.has_value() && cacheEntry.arg.value() == aArg &&
                cacheEntry.layoutId.has_value() && cacheEntry.layoutId.value() == global_layout_id())
                return return_type{ cacheEntry, false };

            cacheEntry.arg = aArg;
            cacheEntry.layoutId = global_layout_id();
            cacheEntry.result = {};

            return return_type{ cacheEntry, true };
        }
        void empty() final
        {
            iEntries.clear();
        }
    private:
        container_type iEntries;
    };

    class i_layout_item : public i_reference_counted, public i_property_owner, public i_geometry, public i_anchorable
    {
    public:
        declare_event(style_sheet_changed, i_optional_style_sheet const&)
    public:
        using abstract_type = i_layout_item;
    public:
        virtual ~i_layout_item() = default;
    public:
        virtual i_string const& id() const = 0;
        virtual void set_id(const i_string& aId) = 0;
    public:
        virtual bool has_style_sheet() const = 0;
        virtual i_style_sheet const& style_sheet() const = 0;
        virtual void clear_style_sheet() = 0;
        virtual void set_style_sheet(i_style_sheet const& aStyleSheet) = 0;
        virtual void set_style_sheet(i_string_view const& aStyleSheet) = 0;
        void set_style_sheet(std::string const& aStyleSheet)
        {
            set_style_sheet(std::string_view{ aStyleSheet });
        }
        void set_style_sheet(std::string_view const& aStyleSheet)
        {
            set_style_sheet(string_view{ aStyleSheet });
        }
    public:
        virtual bool is_layout() const = 0;
        virtual const i_layout& as_layout() const = 0;
        virtual i_layout& as_layout() = 0;
        virtual bool is_spacer() const = 0;
        virtual const i_spacer& as_spacer() const = 0;
        virtual i_spacer& as_spacer() = 0;
        virtual bool is_widget() const = 0;
        virtual const i_widget& as_widget() const = 0;
        virtual i_widget& as_widget() = 0;
    public:
        virtual bool has_parent_layout_item() const = 0;
        virtual const i_layout_item& parent_layout_item() const = 0;
        virtual i_layout_item& parent_layout_item() = 0;
    public:
        virtual bool has_parent_layout() const = 0;
        virtual const i_layout& parent_layout() const = 0;
        virtual i_layout& parent_layout() = 0;
        virtual void set_parent_layout(i_layout* aParentLayout) = 0;
        virtual bool has_parent_widget() const = 0;
        virtual const i_widget& parent_widget() const = 0;
        virtual i_widget& parent_widget() = 0;
        virtual void set_parent_widget(i_widget* aParentWidget) = 0;
        virtual bool has_layout_manager() const = 0;
        virtual const i_widget& layout_manager() const = 0;
        virtual i_widget& layout_manager() = 0;
    public:
        virtual void update_layout(bool aDeferLayout = true, bool aAncestors = false) = 0;
        virtual void layout_as(const point& aPosition, const size& aSize) = 0;
    public:
        virtual void invalidate_combined_transformation() = 0;
        virtual void fix_weightings(bool aRecalculate = true) = 0;
    public:
        virtual void layout_item_enabled(i_layout_item& aItem) = 0;
        virtual void layout_item_disabled(i_layout_item& aItem) = 0;
    public:
        virtual bool visible() const = 0;
    public:
        template <typename LayoutType>
        bool has_ancestor_layout() const
        {
            return find_ancestor_layout<LayoutType>() != nullptr;
        }
        template <typename LayoutType, typename Layout = i_layout> // (Layout: i_layout is incomplete here)
        LayoutType* find_ancestor_layout()
        {
            if (has_parent_layout())
            {
                auto existing = dynamic_cast<LayoutType*>(&parent_layout());
                if (existing != nullptr)
                    return existing;
                return static_cast<Layout&>(parent_layout()).template find_ancestor_layout<LayoutType>();
            }
            return nullptr;
        }
        template <typename LayoutType>
        LayoutType& ancestor_layout()
        {
            auto existing = find_ancestor_layout<LayoutType>();
            if (existing != nullptr)
                return *existing;
            throw ancestor_layout_type_not_found();
        }
        bool same_parent_widget_as(i_layout_item const& aOther) const
        {
            return has_parent_widget() && aOther.has_parent_widget() && &parent_widget() == &aOther.parent_widget();
        }
    public:
        bool has_style_sheet_value(std::string_view const& aSelector, std::string_view const& aProperty) const
        {
            return (has_style_sheet() && style_sheet().has_value(string_view{ aSelector }, string_view{ aProperty })) ||
                service<i_app>().current_style().style_sheet().has_value(string_view{ aSelector }, string_view{ aProperty });
        }
        template <typename T>
        std::optional<T> style_sheet_value_maybe(std::string_view const& aSelector, std::string_view const& aProperty) const
        {
            auto result = style_sheet().evaluate<T>(aSelector, aProperty, service<i_app>().current_style().style_sheet());
            if (result != nullptr)
                return std::make_optional(*result);
            return std::nullopt;
        }
        template <typename T>
        T const& style_sheet_value(std::string_view const& aSelector, std::string_view const& aProperty) const
        {
            auto result = style_sheet().evaluate<T>(aSelector, aProperty, service<i_app>().current_style().style_sheet());
            if (result != nullptr)
                return *result;
            throw no_style_sheet_value();
        }
        template <typename T>
        T const& style_sheet_value(std::string_view const& aSelector, std::string_view const& aProperty, T const& aDefault) const
        {
            auto result = style_sheet().evaluate<T>(aSelector, aProperty, service<i_app>().current_style().style_sheet());
            if (result != nullptr)
                return *result;
            return aDefault;
        }
        template <typename T>
        T const& style_sheet_value(std::string_view const& aSelector, std::string_view const& aProperty, T&& aDefault) const
        {
            auto result = style_sheet().evaluate<T>(aSelector, aProperty, service<i_app>().current_style().style_sheet());
            if (result != nullptr)
                return *result;
            thread_local std::optional<T> tResult;
            return tResult.emplace(std::move(aDefault));
        }
    };

    template <typename T>
    class cached_style_sheet_value
    {
    public:
        using value_type = T;
        struct unknown {};
        struct none {};
        using cache_value_type = std::variant<unknown, none, value_type>;
        using default_value_type = std::variant<std::monostate, value_type, std::function<value_type(void)>>;
    public:
        cached_style_sheet_value(i_layout_item& aLayoutItem, std::string_view const& aSelector, std::string_view const& aProperty, default_value_type const& aDefaultValue = std::monostate{}) :
            iLayoutItem{ aLayoutItem },
            iSelector{ aSelector },
            iProperty{ aProperty },
            iDefaultValue{ aDefaultValue }
        {
        }
    public:
        value_type const& value() const
        {
            if (std::holds_alternative<unknown>(iValue))
            {
                if (iLayoutItem.has_style_sheet_value(iSelector, iProperty))
                    iValue = iLayoutItem.template style_sheet_value<value_type>(iSelector, iProperty);
                else
                    iValue = none{};
            }
            if (std::holds_alternative<value_type>(iValue))
                return std::get<value_type>(iValue);
            else
                return std::visit([&](auto const& arg) -> value_type const&
                    {
                        using arg_type = std::decay_t<decltype(arg)>;
                        if constexpr (std::is_same_v<std::monostate, arg_type>)
                            throw std::logic_error("neogfx::cached_style_sheet_value: no default value");
                        else if constexpr (std::is_same_v<value_type, arg_type>)
                            return arg;
                        else
                        {
                            thread_local std::optional<value_type> tResult;
                            return tResult.emplace(arg());
                        }
                    }, iDefaultValue);
        }
        void set_default_value(default_value_type const& aDefaultValue)
        {
            iDefaultValue = aDefaultValue;
        }
        void reset()
        {
            iValue = unknown{};
        }
    private:
        i_layout_item& iLayoutItem;
        std::string iSelector;
        std::string iProperty;
        mutable cache_value_type iValue = unknown{};
        default_value_type iDefaultValue;
    };

    #define define_style_sheet_value( name, type, property, default_value ) cached_style_sheet_value<type> name = { *this, "." + class_name(), property, [&](){ return default_value; } };

    template <typename LayoutItemType, layout_item_category ParentItemCategory = layout_item_category::Unspecified>
    class size_policy_of_parent : public LayoutItemType
    {
    private:
        typedef LayoutItemType base_type;
    public:
        using base_type::base_type;
    public:
        neogfx::size_policy size_policy() const override
        {
            if (base_type::has_size_policy())
            {
                return base_type::size_policy();
            }
            else if (base_type::has_parent_layout_item())
            {
                if constexpr (ParentItemCategory == layout_item_category::Layout)
                {
                    if (base_type::has_parent_layout())
                        return base_type::parent_layout().size_policy();
                    return base_type::size_policy();
                }
                else if constexpr (ParentItemCategory == layout_item_category::Widget)
                {
                    if (base_type::has_parent_widget())
                        return base_type::parent_widget().size_policy();
                    return base_type::size_policy();
                }
                else
                    return base_type::parent_layout_item().size_policy();
            }
            return base_type::size_policy();
        }
    };
}

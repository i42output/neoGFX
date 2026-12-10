// project.hpp
/*
  neoGFX Design Studio
  Copyright(C) 2020 Leigh Johnston
  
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

#include <neogfx/tools/DesignStudio/DesignStudio.hpp>
#include <filesystem>
#include <set>
#include <vector>
#include <string>
#include <optional>
#include <neogfx/gui/mvc/model.hpp>
#include <neogfx/tools/DesignStudio/i_project.hpp>
#include <neogfx/tools/DesignStudio/element.hpp>

namespace neogfx::DesignStudio
{
    class i_project_manager;

    class project : public reference_counted<mvc::model<i_project>>
    {
    public:
        define_declared_event(ElementAdded, element_added, i_element&)
        define_declared_event(ElementRemoved, element_removed, i_element&)
        define_declared_event(ElementMoved, element_moved, i_element&)
        define_declared_event(ElementModifiedChanged, element_modified_changed, i_element&)
    public:
        typedef i_project abstract_type;
    public:
        project(i_project_manager& aManager);
    public:
        i_project_manager& manager() const override;
    public:
        void create(const i_string& aName, const i_string& aNamespace) override;
        void open(const i_string& aPath) override;
        void save(const i_string& aPath) override;
        void add_file(const i_string& aPath) override;
        std::uint32_t file_count() const override;
        std::uint32_t element_file(i_element const& aElement) const override;
    public:
        std::uint32_t translation_language_count(std::uint32_t aFile) const override;
        i_string const& translation_language(std::uint32_t aFile, std::uint32_t aLanguageIndex) const override;
        void add_translation_language(std::uint32_t aFile, i_string const& aLanguage) override;
        std::uint32_t translation_count(std::uint32_t aFile, i_string const& aLanguage) const override;
        void translation(std::uint32_t aFile, i_string const& aLanguage, std::uint32_t aIndex, i_string& aSource, i_string& aContext, i_string& aPlurality, i_string& aTarget) const override;
        void set_translation(std::uint32_t aFile, i_string const& aLanguage, std::uint32_t aIndex, i_string const& aSource, i_string const& aContext, i_string const& aPlurality, i_string const& aTarget) override;
        i_string const& design_language() const override;
        void set_design_language(i_string const& aLanguage) override;
        void design_translation(i_element const& aElement, i_string const& aString, i_string& aResult) const override;
    public:
        bool has_path() const override;
        const i_string& path() const override;
        const i_string& name() const override;
        const i_string& namespace_() const override;
    public:
        const i_element& root() const override;
        i_element& root() override;
    public:
        i_element& create_element(i_element& aParent, const i_string& aType, const i_string& aElementId = string{}) override;
        void remove_element(i_element& aElement) override;
        void move_element(i_element& aElement, i_element& aNewParent, i_element const* aBefore = nullptr) override;
    public:
        i_element& open_element(const i_string& aType, const i_string& aElementId = string{}) override;
        bool in_project(i_element const& aElement) const override;
        void add_to_project(i_element& aElement) override;
    public:
        bool element_modified(i_element const& aElement) const override;
        void set_element_modified(i_element& aElement, bool aModified = true) override;
    private:
        struct nrc_file
        {
            std::filesystem::path path;
            std::vector<neolib::pair<string, string>> attributes; // top level items other than ui (in order; "#ui": where ui goes)
            std::string saved; // contents when last loaded/saved (unchanged files aren't rewritten)
        };
        struct translation_table
        {
            string language;
            translation_list translations;
            std::optional<translation_list> saved; // translations when last loaded/saved (unchanged files aren't rewritten)
        };
        using translation_tables = std::vector<translation_table>; // (a .nrc file's, one per language)
    private:
        void load_nrc(std::filesystem::path const& aPath);
        std::size_t file_of(i_element const& aTopLevelElement) const;
        std::string generate_nrc(std::size_t aFile) const;
        void load_translations(std::size_t aFile);
        void save_translations(std::size_t aFile);
        translation_tables& file_translations(std::uint32_t aFile);
        translation_tables const& file_translations(std::uint32_t aFile) const;
        translation_table& language_translations(std::uint32_t aFile, i_string const& aLanguage);
        translation_table const& language_translations(std::uint32_t aFile, i_string const& aLanguage) const;
    private:
        i_project_manager& iManager;
        std::vector<nrc_file> iFiles;
        std::vector<translation_tables> iTranslations; // (by file: the primary file's can exist before it does (a new project))
        string iDesignLanguage;
        ref_ptr<i_element> iRoot;
        std::vector<i_element const*> iOpenedElements; // (opened beside the project rather than part of it: see open_element)
        std::set<i_element const*> iModifiedElements; // (see element_modified)
        bool iLoading = false; // (elements being loaded aren't modified)
        string iName;
        string iNamespace;
        string iPath;
    };
}
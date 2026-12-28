-- neogfx.adb
--
-- neogfx C++ App/Game Engine
-- Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
--
-- Made by tools/generate_bindings.py from src/api.def: do not edit.
--

with Interfaces.C;         use Interfaces.C;
with Interfaces.C.Strings; use Interfaces.C.Strings;

package body Neogfx is

   function Version return String is
      function C_Version return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_version";
   begin
      return Value (C_Version);
   end Version;

   procedure Init (Name : String := ""; Options : String := "") is
      procedure C_Init (Name : char_array; Options : char_array)
        with Import, Convention => C, External_Name => "neogfx_init";
   begin
      C_Init (To_C (Name), To_C (Options));
   end Init;

   function Hosted return Boolean is
      function C_Hosted return int
        with Import, Convention => C, External_Name => "neogfx_hosted";
   begin
      return C_Hosted /= 0;
   end Hosted;

   function Exec return Integer is
      function C_Exec return int
        with Import, Convention => C, External_Name => "neogfx_exec";
   begin
      return Integer (C_Exec);
   end Exec;

   procedure Quit (Code : Integer := 0) is
      procedure C_Quit (Code : int)
        with Import, Convention => C, External_Name => "neogfx_quit";
   begin
      C_Quit (int (Code));
   end Quit;

   function Process_Events (Timeout : Integer := 0) return Boolean is
      function C_Process_Events (Timeout : int) return int
        with Import, Convention => C, External_Name => "neogfx_process_events";
   begin
      return C_Process_Events (int (Timeout)) /= 0;
   end Process_Events;

   function Next_Event (Timeout : Integer := 0) return Boolean is
      function C_Next_Event (Timeout : int) return int
        with Import, Convention => C, External_Name => "neogfx_next_event";
   begin
      return C_Next_Event (int (Timeout)) /= 0;
   end Next_Event;

   function Running return Boolean is
      function C_Running return int
        with Import, Convention => C, External_Name => "neogfx_running";
   begin
      return C_Running /= 0;
   end Running;

   function Event_Object return Integer is
      function C_Event_Object return int
        with Import, Convention => C, External_Name => "neogfx_event_object";
   begin
      return Integer (C_Event_Object);
   end Event_Object;

   function Event_Name return String is
      function C_Event_Name return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_event_name";
   begin
      return Value (C_Event_Name);
   end Event_Name;

   function Event_Value return Long_Float is
      function C_Event_Value return double
        with Import, Convention => C, External_Name => "neogfx_event_value";
   begin
      return Long_Float (C_Event_Value);
   end Event_Value;

   function Event_Text return String is
      function C_Event_Text return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_event_text";
   begin
      return Value (C_Event_Text);
   end Event_Text;

   function Event_X return Long_Float is
      function C_Event_X return double
        with Import, Convention => C, External_Name => "neogfx_event_x";
   begin
      return Long_Float (C_Event_X);
   end Event_X;

   function Event_Y return Long_Float is
      function C_Event_Y return double
        with Import, Convention => C, External_Name => "neogfx_event_y";
   begin
      return Long_Float (C_Event_Y);
   end Event_Y;

   function Event_Z return Long_Float is
      function C_Event_Z return double
        with Import, Convention => C, External_Name => "neogfx_event_z";
   begin
      return Long_Float (C_Event_Z);
   end Event_Z;

   function Time return Long_Float is
      function C_Time return double
        with Import, Convention => C, External_Name => "neogfx_time";
   begin
      return Long_Float (C_Time);
   end Time;

   procedure Message_Box (Title : String; Text : String) is
      procedure C_Message_Box (Title : char_array; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_message_box";
   begin
      C_Message_Box (To_C (Title), To_C (Text));
   end Message_Box;

   function Question (Title : String; Text : String) return Boolean is
      function C_Question (Title : char_array; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_question";
   begin
      return C_Question (To_C (Title), To_C (Text)) /= 0;
   end Question;

   function Open_File (Title : String := "") return String is
      function C_Open_File (Title : char_array) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_open_file";
   begin
      return Value (C_Open_File (To_C (Title)));
   end Open_File;

   function Save_File (Title : String := "") return String is
      function C_Save_File (Title : char_array) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_save_file";
   begin
      return Value (C_Save_File (To_C (Title)));
   end Save_File;

   function Choose_Folder (Title : String := "") return String is
      function C_Choose_Folder (Title : char_array) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_choose_folder";
   begin
      return Value (C_Choose_Folder (To_C (Title)));
   end Choose_Folder;

   function Choose_Color (Color : String := "") return String is
      function C_Choose_Color (Color : char_array) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_choose_color";
   begin
      return Value (C_Choose_Color (To_C (Color)));
   end Choose_Color;

   function Choose_Font return String is
      function C_Choose_Font return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_choose_font";
   begin
      return Value (C_Choose_Font);
   end Choose_Font;

   procedure Object_Destroy (Self : Integer) is
      procedure C_Object_Destroy (Self : int)
        with Import, Convention => C, External_Name => "neogfx_object_destroy";
   begin
      C_Object_Destroy (int (Self));
   end Object_Destroy;

   function Object_Exists (Self : Integer) return Boolean is
      function C_Object_Exists (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_object_exists";
   begin
      return C_Object_Exists (int (Self)) /= 0;
   end Object_Exists;

   procedure Object_Listen (Self : Integer; Event : String) is
      procedure C_Object_Listen (Self : int; Event : char_array)
        with Import, Convention => C, External_Name => "neogfx_object_listen";
   begin
      C_Object_Listen (int (Self), To_C (Event));
   end Object_Listen;

   procedure Object_On_Call (Self : Integer; Event : String; Function_Name : String) is
      procedure C_Object_On_Call (Self : int; Event : char_array; Function_Name : char_array)
        with Import, Convention => C, External_Name => "neogfx_object_on_call";
   begin
      C_Object_On_Call (int (Self), To_C (Event), To_C (Function_Name));
   end Object_On_Call;

   function Timer_New (Interval : Integer) return Integer is
      function C_Timer_New (Interval : int) return int
        with Import, Convention => C, External_Name => "neogfx_timer_new";
   begin
      return Integer (C_Timer_New (int (Interval)));
   end Timer_New;

   procedure Timer_Start (Self : Integer) is
      procedure C_Timer_Start (Self : int)
        with Import, Convention => C, External_Name => "neogfx_timer_start";
   begin
      C_Timer_Start (int (Self));
   end Timer_Start;

   procedure Timer_Stop (Self : Integer) is
      procedure C_Timer_Stop (Self : int)
        with Import, Convention => C, External_Name => "neogfx_timer_stop";
   begin
      C_Timer_Stop (int (Self));
   end Timer_Stop;

   function Menu_New (Parent : Integer; Title : String) return Integer is
      function C_Menu_New (Parent : int; Title : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_menu_new";
   begin
      return Integer (C_Menu_New (int (Parent), To_C (Title)));
   end Menu_New;

   procedure Menu_Add_Separator (Self : Integer) is
      procedure C_Menu_Add_Separator (Self : int)
        with Import, Convention => C, External_Name => "neogfx_menu_add_separator";
   begin
      C_Menu_Add_Separator (int (Self));
   end Menu_Add_Separator;

   function Context_Menu_New (Widget : Integer) return Integer is
      function C_Context_Menu_New (Widget : int) return int
        with Import, Convention => C, External_Name => "neogfx_context_menu_new";
   begin
      return Integer (C_Context_Menu_New (int (Widget)));
   end Context_Menu_New;

   function Action_New (Parent : Integer; Text : String; Image : String := "") return Integer is
      function C_Action_New (Parent : int; Text : char_array; Image : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_action_new";
   begin
      return Integer (C_Action_New (int (Parent), To_C (Text), To_C (Image)));
   end Action_New;

   function Action_Enabled (Self : Integer) return Boolean is
      function C_Action_Enabled (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_action_enabled";
   begin
      return C_Action_Enabled (int (Self)) /= 0;
   end Action_Enabled;

   procedure Action_Set_Enabled (Self : Integer; Enabled : Boolean) is
      procedure C_Action_Set_Enabled (Self : int; Enabled : int)
        with Import, Convention => C, External_Name => "neogfx_action_set_enabled";
   begin
      C_Action_Set_Enabled (int (Self), Boolean'Pos (Enabled));
   end Action_Set_Enabled;

   procedure Layout_Set_Spacing (Self : Integer; X : Long_Float; Y : Long_Float) is
      procedure C_Layout_Set_Spacing (Self : int; X : double; Y : double)
        with Import, Convention => C, External_Name => "neogfx_layout_set_spacing";
   begin
      C_Layout_Set_Spacing (int (Self), double (X), double (Y));
   end Layout_Set_Spacing;

   procedure Layout_Set_Padding (Self : Integer; Left : Long_Float; Top : Long_Float; Right : Long_Float; Bottom : Long_Float) is
      procedure C_Layout_Set_Padding (Self : int; Left : double; Top : double; Right : double; Bottom : double)
        with Import, Convention => C, External_Name => "neogfx_layout_set_padding";
   begin
      C_Layout_Set_Padding (int (Self), double (Left), double (Top), double (Right), double (Bottom));
   end Layout_Set_Padding;

   procedure Layout_Add_Spacer (Self : Integer) is
      procedure C_Layout_Add_Spacer (Self : int)
        with Import, Convention => C, External_Name => "neogfx_layout_add_spacer";
   begin
      C_Layout_Add_Spacer (int (Self));
   end Layout_Add_Spacer;

   function Vertical_Layout_New (Parent : Integer) return Integer is
      function C_Vertical_Layout_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_vertical_layout_new";
   begin
      return Integer (C_Vertical_Layout_New (int (Parent)));
   end Vertical_Layout_New;

   function Horizontal_Layout_New (Parent : Integer) return Integer is
      function C_Horizontal_Layout_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_horizontal_layout_new";
   begin
      return Integer (C_Horizontal_Layout_New (int (Parent)));
   end Horizontal_Layout_New;

   function Grid_Layout_New (Parent : Integer; Rows : Integer; Columns : Integer) return Integer is
      function C_Grid_Layout_New (Parent : int; Rows : int; Columns : int) return int
        with Import, Convention => C, External_Name => "neogfx_grid_layout_new";
   begin
      return Integer (C_Grid_Layout_New (int (Parent), int (Rows), int (Columns)));
   end Grid_Layout_New;

   function Flow_Layout_New (Parent : Integer) return Integer is
      function C_Flow_Layout_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_flow_layout_new";
   begin
      return Integer (C_Flow_Layout_New (int (Parent)));
   end Flow_Layout_New;

   function Stack_Layout_New (Parent : Integer) return Integer is
      function C_Stack_Layout_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_stack_layout_new";
   begin
      return Integer (C_Stack_Layout_New (int (Parent)));
   end Stack_Layout_New;

   function Border_Layout_New (Parent : Integer) return Integer is
      function C_Border_Layout_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_border_layout_new";
   begin
      return Integer (C_Border_Layout_New (int (Parent)));
   end Border_Layout_New;

   function Border_Area_New (Border_Layout : Integer; Position : String) return Integer is
      function C_Border_Area_New (Border_Layout : int; Position : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_border_area_new";
   begin
      return Integer (C_Border_Area_New (int (Border_Layout), To_C (Position)));
   end Border_Area_New;

   function Widget_Visible (Self : Integer) return Boolean is
      function C_Widget_Visible (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_widget_visible";
   begin
      return C_Widget_Visible (int (Self)) /= 0;
   end Widget_Visible;

   procedure Widget_Set_Visible (Self : Integer; Visible : Boolean) is
      procedure C_Widget_Set_Visible (Self : int; Visible : int)
        with Import, Convention => C, External_Name => "neogfx_widget_set_visible";
   begin
      C_Widget_Set_Visible (int (Self), Boolean'Pos (Visible));
   end Widget_Set_Visible;

   function Widget_Enabled (Self : Integer) return Boolean is
      function C_Widget_Enabled (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_widget_enabled";
   begin
      return C_Widget_Enabled (int (Self)) /= 0;
   end Widget_Enabled;

   procedure Widget_Set_Enabled (Self : Integer; Enabled : Boolean) is
      procedure C_Widget_Set_Enabled (Self : int; Enabled : int)
        with Import, Convention => C, External_Name => "neogfx_widget_set_enabled";
   begin
      C_Widget_Set_Enabled (int (Self), Boolean'Pos (Enabled));
   end Widget_Set_Enabled;

   function Widget_Width (Self : Integer) return Long_Float is
      function C_Widget_Width (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_widget_width";
   begin
      return Long_Float (C_Widget_Width (int (Self)));
   end Widget_Width;

   function Widget_Height (Self : Integer) return Long_Float is
      function C_Widget_Height (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_widget_height";
   begin
      return Long_Float (C_Widget_Height (int (Self)));
   end Widget_Height;

   function Widget_Opacity (Self : Integer) return Long_Float is
      function C_Widget_Opacity (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_widget_opacity";
   begin
      return Long_Float (C_Widget_Opacity (int (Self)));
   end Widget_Opacity;

   procedure Widget_Set_Opacity (Self : Integer; Opacity : Long_Float) is
      procedure C_Widget_Set_Opacity (Self : int; Opacity : double)
        with Import, Convention => C, External_Name => "neogfx_widget_set_opacity";
   begin
      C_Widget_Set_Opacity (int (Self), double (Opacity));
   end Widget_Set_Opacity;

   procedure Widget_Set_Minimum_Size (Self : Integer; Width : Long_Float; Height : Long_Float) is
      procedure C_Widget_Set_Minimum_Size (Self : int; Width : double; Height : double)
        with Import, Convention => C, External_Name => "neogfx_widget_set_minimum_size";
   begin
      C_Widget_Set_Minimum_Size (int (Self), double (Width), double (Height));
   end Widget_Set_Minimum_Size;

   procedure Widget_Set_Maximum_Size (Self : Integer; Width : Long_Float; Height : Long_Float) is
      procedure C_Widget_Set_Maximum_Size (Self : int; Width : double; Height : double)
        with Import, Convention => C, External_Name => "neogfx_widget_set_maximum_size";
   begin
      C_Widget_Set_Maximum_Size (int (Self), double (Width), double (Height));
   end Widget_Set_Maximum_Size;

   procedure Widget_Set_Fixed_Size (Self : Integer; Width : Long_Float; Height : Long_Float) is
      procedure C_Widget_Set_Fixed_Size (Self : int; Width : double; Height : double)
        with Import, Convention => C, External_Name => "neogfx_widget_set_fixed_size";
   begin
      C_Widget_Set_Fixed_Size (int (Self), double (Width), double (Height));
   end Widget_Set_Fixed_Size;

   procedure Widget_Set_Weight (Self : Integer; Horizontal : Long_Float; Vertical : Long_Float) is
      procedure C_Widget_Set_Weight (Self : int; Horizontal : double; Vertical : double)
        with Import, Convention => C, External_Name => "neogfx_widget_set_weight";
   begin
      C_Widget_Set_Weight (int (Self), double (Horizontal), double (Vertical));
   end Widget_Set_Weight;

   procedure Widget_Set_Background_Color (Self : Integer; Color : String) is
      procedure C_Widget_Set_Background_Color (Self : int; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_widget_set_background_color";
   begin
      C_Widget_Set_Background_Color (int (Self), To_C (Color));
   end Widget_Set_Background_Color;

   procedure Widget_Set_Foreground_Color (Self : Integer; Color : String) is
      procedure C_Widget_Set_Foreground_Color (Self : int; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_widget_set_foreground_color";
   begin
      C_Widget_Set_Foreground_Color (int (Self), To_C (Color));
   end Widget_Set_Foreground_Color;

   procedure Widget_Set_Font (Self : Integer; Family : String; Size : Long_Float; Style : String := "") is
      procedure C_Widget_Set_Font (Self : int; Family : char_array; Size : double; Style : char_array)
        with Import, Convention => C, External_Name => "neogfx_widget_set_font";
   begin
      C_Widget_Set_Font (int (Self), To_C (Family), double (Size), To_C (Style));
   end Widget_Set_Font;

   procedure Widget_Focus (Self : Integer) is
      procedure C_Widget_Focus (Self : int)
        with Import, Convention => C, External_Name => "neogfx_widget_focus";
   begin
      C_Widget_Focus (int (Self));
   end Widget_Focus;

   function Window_New (Title : String; Width : Long_Float := 0.0; Height : Long_Float := 0.0) return Integer is
      function C_Window_New (Title : char_array; Width : double; Height : double) return int
        with Import, Convention => C, External_Name => "neogfx_window_new";
   begin
      return Integer (C_Window_New (To_C (Title), double (Width), double (Height)));
   end Window_New;

   function Window_Title (Self : Integer) return String is
      function C_Window_Title (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_window_title";
   begin
      return Value (C_Window_Title (int (Self)));
   end Window_Title;

   procedure Window_Set_Title (Self : Integer; Title : String) is
      procedure C_Window_Set_Title (Self : int; Title : char_array)
        with Import, Convention => C, External_Name => "neogfx_window_set_title";
   begin
      C_Window_Set_Title (int (Self), To_C (Title));
   end Window_Set_Title;

   function Window_Is_Open (Self : Integer) return Boolean is
      function C_Window_Is_Open (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_window_is_open";
   begin
      return C_Window_Is_Open (int (Self)) /= 0;
   end Window_Is_Open;

   procedure Window_Close (Self : Integer) is
      procedure C_Window_Close (Self : int)
        with Import, Convention => C, External_Name => "neogfx_window_close";
   begin
      C_Window_Close (int (Self));
   end Window_Close;

   function Dialog_New (Parent : Integer; Title : String; Width : Long_Float; Height : Long_Float; Buttons : String := "") return Integer is
      function C_Dialog_New (Parent : int; Title : char_array; Width : double; Height : double; Buttons : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_dialog_new";
   begin
      return Integer (C_Dialog_New (int (Parent), To_C (Title), double (Width), double (Height), To_C (Buttons)));
   end Dialog_New;

   function Dialog_Run (Self : Integer) return Boolean is
      function C_Dialog_Run (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_dialog_run";
   begin
      return C_Dialog_Run (int (Self)) /= 0;
   end Dialog_Run;

   procedure Dialog_Accept (Self : Integer) is
      procedure C_Dialog_Accept (Self : int)
        with Import, Convention => C, External_Name => "neogfx_dialog_accept";
   begin
      C_Dialog_Accept (int (Self));
   end Dialog_Accept;

   procedure Dialog_Reject (Self : Integer) is
      procedure C_Dialog_Reject (Self : int)
        with Import, Convention => C, External_Name => "neogfx_dialog_reject";
   begin
      C_Dialog_Reject (int (Self));
   end Dialog_Reject;

   function Label_New (Parent : Integer; Text : String := "") return Integer is
      function C_Label_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_label_new";
   begin
      return Integer (C_Label_New (int (Parent), To_C (Text)));
   end Label_New;

   function Label_Text (Self : Integer) return String is
      function C_Label_Text (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_label_text";
   begin
      return Value (C_Label_Text (int (Self)));
   end Label_Text;

   procedure Label_Set_Text (Self : Integer; Text : String) is
      procedure C_Label_Set_Text (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_label_set_text";
   begin
      C_Label_Set_Text (int (Self), To_C (Text));
   end Label_Set_Text;

   procedure Label_Set_Image (Self : Integer; Path : String) is
      procedure C_Label_Set_Image (Self : int; Path : char_array)
        with Import, Convention => C, External_Name => "neogfx_label_set_image";
   begin
      C_Label_Set_Image (int (Self), To_C (Path));
   end Label_Set_Image;

   function Text_Widget_New (Parent : Integer; Text : String := "") return Integer is
      function C_Text_Widget_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_text_widget_new";
   begin
      return Integer (C_Text_Widget_New (int (Parent), To_C (Text)));
   end Text_Widget_New;

   function Text_Widget_Text (Self : Integer) return String is
      function C_Text_Widget_Text (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_text_widget_text";
   begin
      return Value (C_Text_Widget_Text (int (Self)));
   end Text_Widget_Text;

   procedure Text_Widget_Set_Text (Self : Integer; Text : String) is
      procedure C_Text_Widget_Set_Text (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_text_widget_set_text";
   begin
      C_Text_Widget_Set_Text (int (Self), To_C (Text));
   end Text_Widget_Set_Text;

   function Push_Button_New (Parent : Integer; Text : String := "") return Integer is
      function C_Push_Button_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_push_button_new";
   begin
      return Integer (C_Push_Button_New (int (Parent), To_C (Text)));
   end Push_Button_New;

   function Check_Box_New (Parent : Integer; Text : String := ""; Checked : Boolean := False) return Integer is
      function C_Check_Box_New (Parent : int; Text : char_array; Checked : int) return int
        with Import, Convention => C, External_Name => "neogfx_check_box_new";
   begin
      return Integer (C_Check_Box_New (int (Parent), To_C (Text), Boolean'Pos (Checked)));
   end Check_Box_New;

   function Radio_Button_New (Parent : Integer; Text : String := ""; Checked : Boolean := False) return Integer is
      function C_Radio_Button_New (Parent : int; Text : char_array; Checked : int) return int
        with Import, Convention => C, External_Name => "neogfx_radio_button_new";
   begin
      return Integer (C_Radio_Button_New (int (Parent), To_C (Text), Boolean'Pos (Checked)));
   end Radio_Button_New;

   function Button_Text (Self : Integer) return String is
      function C_Button_Text (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_button_text";
   begin
      return Value (C_Button_Text (int (Self)));
   end Button_Text;

   procedure Button_Set_Text (Self : Integer; Text : String) is
      procedure C_Button_Set_Text (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_button_set_text";
   begin
      C_Button_Set_Text (int (Self), To_C (Text));
   end Button_Set_Text;

   function Button_Checked (Self : Integer) return Boolean is
      function C_Button_Checked (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_button_checked";
   begin
      return C_Button_Checked (int (Self)) /= 0;
   end Button_Checked;

   procedure Button_Set_Checked (Self : Integer; Checked : Boolean) is
      procedure C_Button_Set_Checked (Self : int; Checked : int)
        with Import, Convention => C, External_Name => "neogfx_button_set_checked";
   begin
      C_Button_Set_Checked (int (Self), Boolean'Pos (Checked));
   end Button_Set_Checked;

   procedure Button_Set_Image (Self : Integer; Path : String) is
      procedure C_Button_Set_Image (Self : int; Path : char_array)
        with Import, Convention => C, External_Name => "neogfx_button_set_image";
   begin
      C_Button_Set_Image (int (Self), To_C (Path));
   end Button_Set_Image;

   function Flashing_Button_New (Parent : Integer; Text : String) return Integer is
      function C_Flashing_Button_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_flashing_button_new";
   begin
      return Integer (C_Flashing_Button_New (int (Parent), To_C (Text)));
   end Flashing_Button_New;

   function Flashing_Button_Blinking (Self : Integer) return Boolean is
      function C_Flashing_Button_Blinking (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_flashing_button_blinking";
   begin
      return C_Flashing_Button_Blinking (int (Self)) /= 0;
   end Flashing_Button_Blinking;

   procedure Flashing_Button_Set_Blinking (Self : Integer; Blinking : Boolean) is
      procedure C_Flashing_Button_Set_Blinking (Self : int; Blinking : int)
        with Import, Convention => C, External_Name => "neogfx_flashing_button_set_blinking";
   begin
      C_Flashing_Button_Set_Blinking (int (Self), Boolean'Pos (Blinking));
   end Flashing_Button_Set_Blinking;

   function Color_Widget_New (Parent : Integer; Color : String) return Integer is
      function C_Color_Widget_New (Parent : int; Color : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_color_widget_new";
   begin
      return Integer (C_Color_Widget_New (int (Parent), To_C (Color)));
   end Color_Widget_New;

   function Color_Widget_Color (Self : Integer) return String is
      function C_Color_Widget_Color (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_color_widget_color";
   begin
      return Value (C_Color_Widget_Color (int (Self)));
   end Color_Widget_Color;

   procedure Color_Widget_Set_Color (Self : Integer; Color : String) is
      procedure C_Color_Widget_Set_Color (Self : int; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_color_widget_set_color";
   begin
      C_Color_Widget_Set_Color (int (Self), To_C (Color));
   end Color_Widget_Set_Color;

   function Slider_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer is
      function C_Slider_New (Parent : int; Minimum : double; Maximum : double; Value : double) return int
        with Import, Convention => C, External_Name => "neogfx_slider_new";
   begin
      return Integer (C_Slider_New (int (Parent), double (Minimum), double (Maximum), double (Value)));
   end Slider_New;

   function Slider_Value (Self : Integer) return Long_Float is
      function C_Slider_Value (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_slider_value";
   begin
      return Long_Float (C_Slider_Value (int (Self)));
   end Slider_Value;

   procedure Slider_Set_Value (Self : Integer; Value : Long_Float) is
      procedure C_Slider_Set_Value (Self : int; Value : double)
        with Import, Convention => C, External_Name => "neogfx_slider_set_value";
   begin
      C_Slider_Set_Value (int (Self), double (Value));
   end Slider_Set_Value;

   procedure Slider_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float) is
      procedure C_Slider_Set_Range (Self : int; Minimum : double; Maximum : double)
        with Import, Convention => C, External_Name => "neogfx_slider_set_range";
   begin
      C_Slider_Set_Range (int (Self), double (Minimum), double (Maximum));
   end Slider_Set_Range;

   procedure Slider_Set_Step (Self : Integer; Step : Long_Float) is
      procedure C_Slider_Set_Step (Self : int; Step : double)
        with Import, Convention => C, External_Name => "neogfx_slider_set_step";
   begin
      C_Slider_Set_Step (int (Self), double (Step));
   end Slider_Set_Step;

   function Spin_Box_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer is
      function C_Spin_Box_New (Parent : int; Minimum : double; Maximum : double; Value : double) return int
        with Import, Convention => C, External_Name => "neogfx_spin_box_new";
   begin
      return Integer (C_Spin_Box_New (int (Parent), double (Minimum), double (Maximum), double (Value)));
   end Spin_Box_New;

   function Spin_Box_Value (Self : Integer) return Long_Float is
      function C_Spin_Box_Value (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_spin_box_value";
   begin
      return Long_Float (C_Spin_Box_Value (int (Self)));
   end Spin_Box_Value;

   procedure Spin_Box_Set_Value (Self : Integer; Value : Long_Float) is
      procedure C_Spin_Box_Set_Value (Self : int; Value : double)
        with Import, Convention => C, External_Name => "neogfx_spin_box_set_value";
   begin
      C_Spin_Box_Set_Value (int (Self), double (Value));
   end Spin_Box_Set_Value;

   procedure Spin_Box_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float) is
      procedure C_Spin_Box_Set_Range (Self : int; Minimum : double; Maximum : double)
        with Import, Convention => C, External_Name => "neogfx_spin_box_set_range";
   begin
      C_Spin_Box_Set_Range (int (Self), double (Minimum), double (Maximum));
   end Spin_Box_Set_Range;

   procedure Spin_Box_Set_Step (Self : Integer; Step : Long_Float) is
      procedure C_Spin_Box_Set_Step (Self : int; Step : double)
        with Import, Convention => C, External_Name => "neogfx_spin_box_set_step";
   begin
      C_Spin_Box_Set_Step (int (Self), double (Step));
   end Spin_Box_Set_Step;

   function Slider_Box_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer is
      function C_Slider_Box_New (Parent : int; Minimum : double; Maximum : double; Value : double) return int
        with Import, Convention => C, External_Name => "neogfx_slider_box_new";
   begin
      return Integer (C_Slider_Box_New (int (Parent), double (Minimum), double (Maximum), double (Value)));
   end Slider_Box_New;

   function Slider_Box_Value (Self : Integer) return Long_Float is
      function C_Slider_Box_Value (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_slider_box_value";
   begin
      return Long_Float (C_Slider_Box_Value (int (Self)));
   end Slider_Box_Value;

   procedure Slider_Box_Set_Value (Self : Integer; Value : Long_Float) is
      procedure C_Slider_Box_Set_Value (Self : int; Value : double)
        with Import, Convention => C, External_Name => "neogfx_slider_box_set_value";
   begin
      C_Slider_Box_Set_Value (int (Self), double (Value));
   end Slider_Box_Set_Value;

   procedure Slider_Box_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float) is
      procedure C_Slider_Box_Set_Range (Self : int; Minimum : double; Maximum : double)
        with Import, Convention => C, External_Name => "neogfx_slider_box_set_range";
   begin
      C_Slider_Box_Set_Range (int (Self), double (Minimum), double (Maximum));
   end Slider_Box_Set_Range;

   procedure Slider_Box_Set_Step (Self : Integer; Step : Long_Float) is
      procedure C_Slider_Box_Set_Step (Self : int; Step : double)
        with Import, Convention => C, External_Name => "neogfx_slider_box_set_step";
   begin
      C_Slider_Box_Set_Step (int (Self), double (Step));
   end Slider_Box_Set_Step;

   function Progress_Bar_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer is
      function C_Progress_Bar_New (Parent : int; Minimum : double; Maximum : double; Value : double) return int
        with Import, Convention => C, External_Name => "neogfx_progress_bar_new";
   begin
      return Integer (C_Progress_Bar_New (int (Parent), double (Minimum), double (Maximum), double (Value)));
   end Progress_Bar_New;

   function Progress_Bar_Value (Self : Integer) return Long_Float is
      function C_Progress_Bar_Value (Self : int) return double
        with Import, Convention => C, External_Name => "neogfx_progress_bar_value";
   begin
      return Long_Float (C_Progress_Bar_Value (int (Self)));
   end Progress_Bar_Value;

   procedure Progress_Bar_Set_Value (Self : Integer; Value : Long_Float) is
      procedure C_Progress_Bar_Set_Value (Self : int; Value : double)
        with Import, Convention => C, External_Name => "neogfx_progress_bar_set_value";
   begin
      C_Progress_Bar_Set_Value (int (Self), double (Value));
   end Progress_Bar_Set_Value;

   procedure Progress_Bar_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float) is
      procedure C_Progress_Bar_Set_Range (Self : int; Minimum : double; Maximum : double)
        with Import, Convention => C, External_Name => "neogfx_progress_bar_set_range";
   begin
      C_Progress_Bar_Set_Range (int (Self), double (Minimum), double (Maximum));
   end Progress_Bar_Set_Range;

   function Text_Edit_New (Parent : Integer; Text : String := "") return Integer is
      function C_Text_Edit_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_text_edit_new";
   begin
      return Integer (C_Text_Edit_New (int (Parent), To_C (Text)));
   end Text_Edit_New;

   function Line_Edit_New (Parent : Integer; Text : String := "") return Integer is
      function C_Line_Edit_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_line_edit_new";
   begin
      return Integer (C_Line_Edit_New (int (Parent), To_C (Text)));
   end Line_Edit_New;

   function Text_Edit_Text (Self : Integer) return String is
      function C_Text_Edit_Text (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_text_edit_text";
   begin
      return Value (C_Text_Edit_Text (int (Self)));
   end Text_Edit_Text;

   procedure Text_Edit_Set_Text (Self : Integer; Text : String) is
      procedure C_Text_Edit_Set_Text (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_text_edit_set_text";
   begin
      C_Text_Edit_Set_Text (int (Self), To_C (Text));
   end Text_Edit_Set_Text;

   function Text_Edit_Read_Only (Self : Integer) return Boolean is
      function C_Text_Edit_Read_Only (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_text_edit_read_only";
   begin
      return C_Text_Edit_Read_Only (int (Self)) /= 0;
   end Text_Edit_Read_Only;

   procedure Text_Edit_Set_Read_Only (Self : Integer; Read_Only : Boolean) is
      procedure C_Text_Edit_Set_Read_Only (Self : int; Read_Only : int)
        with Import, Convention => C, External_Name => "neogfx_text_edit_set_read_only";
   begin
      C_Text_Edit_Set_Read_Only (int (Self), Boolean'Pos (Read_Only));
   end Text_Edit_Set_Read_Only;

   function Text_Field_New (Parent : Integer; Label : String; Hint : String := "") return Integer is
      function C_Text_Field_New (Parent : int; Label : char_array; Hint : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_text_field_new";
   begin
      return Integer (C_Text_Field_New (int (Parent), To_C (Label), To_C (Hint)));
   end Text_Field_New;

   function Text_Field_Text (Self : Integer) return String is
      function C_Text_Field_Text (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_text_field_text";
   begin
      return Value (C_Text_Field_Text (int (Self)));
   end Text_Field_Text;

   procedure Text_Field_Set_Text (Self : Integer; Text : String) is
      procedure C_Text_Field_Set_Text (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_text_field_set_text";
   begin
      C_Text_Field_Set_Text (int (Self), To_C (Text));
   end Text_Field_Set_Text;

   function Terminal_New (Parent : Integer) return Integer is
      function C_Terminal_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_terminal_new";
   begin
      return Integer (C_Terminal_New (int (Parent)));
   end Terminal_New;

   procedure Terminal_Output (Self : Integer; Text : String) is
      procedure C_Terminal_Output (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_terminal_output";
   begin
      C_Terminal_Output (int (Self), To_C (Text));
   end Terminal_Output;

   function Drop_List_New (Parent : Integer) return Integer is
      function C_Drop_List_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_drop_list_new";
   begin
      return Integer (C_Drop_List_New (int (Parent)));
   end Drop_List_New;

   procedure Drop_List_Add_Item (Self : Integer; Text : String) is
      procedure C_Drop_List_Add_Item (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_drop_list_add_item";
   begin
      C_Drop_List_Add_Item (int (Self), To_C (Text));
   end Drop_List_Add_Item;

   procedure Drop_List_Clear (Self : Integer) is
      procedure C_Drop_List_Clear (Self : int)
        with Import, Convention => C, External_Name => "neogfx_drop_list_clear";
   begin
      C_Drop_List_Clear (int (Self));
   end Drop_List_Clear;

   function Drop_List_Count (Self : Integer) return Integer is
      function C_Drop_List_Count (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_drop_list_count";
   begin
      return Integer (C_Drop_List_Count (int (Self)));
   end Drop_List_Count;

   function Drop_List_Selected (Self : Integer) return Integer is
      function C_Drop_List_Selected (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_drop_list_selected";
   begin
      return Integer (C_Drop_List_Selected (int (Self)));
   end Drop_List_Selected;

   procedure Drop_List_Set_Selected (Self : Integer; Selected : Integer) is
      procedure C_Drop_List_Set_Selected (Self : int; Selected : int)
        with Import, Convention => C, External_Name => "neogfx_drop_list_set_selected";
   begin
      C_Drop_List_Set_Selected (int (Self), int (Selected));
   end Drop_List_Set_Selected;

   function List_View_New (Parent : Integer) return Integer is
      function C_List_View_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_list_view_new";
   begin
      return Integer (C_List_View_New (int (Parent)));
   end List_View_New;

   function Table_View_New (Parent : Integer; Columns : String) return Integer is
      function C_Table_View_New (Parent : int; Columns : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_table_view_new";
   begin
      return Integer (C_Table_View_New (int (Parent), To_C (Columns)));
   end Table_View_New;

   function Tree_View_New (Parent : Integer) return Integer is
      function C_Tree_View_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_tree_view_new";
   begin
      return Integer (C_Tree_View_New (int (Parent)));
   end Tree_View_New;

   function Item_View_Add_Item (Self : Integer; Text : String) return Integer is
      function C_Item_View_Add_Item (Self : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_item_view_add_item";
   begin
      return Integer (C_Item_View_Add_Item (int (Self), To_C (Text)));
   end Item_View_Add_Item;

   procedure Item_View_Remove_Item (Self : Integer; Item : Integer) is
      procedure C_Item_View_Remove_Item (Self : int; Item : int)
        with Import, Convention => C, External_Name => "neogfx_item_view_remove_item";
   begin
      C_Item_View_Remove_Item (int (Self), int (Item));
   end Item_View_Remove_Item;

   procedure Item_View_Clear (Self : Integer) is
      procedure C_Item_View_Clear (Self : int)
        with Import, Convention => C, External_Name => "neogfx_item_view_clear";
   begin
      C_Item_View_Clear (int (Self));
   end Item_View_Clear;

   function Item_View_Count (Self : Integer) return Integer is
      function C_Item_View_Count (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_item_view_count";
   begin
      return Integer (C_Item_View_Count (int (Self)));
   end Item_View_Count;

   function Item_View_Cell (Self : Integer; Item : Integer; Column : Integer) return String is
      function C_Item_View_Cell (Self : int; Item : int; Column : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_item_view_cell";
   begin
      return Value (C_Item_View_Cell (int (Self), int (Item), int (Column)));
   end Item_View_Cell;

   procedure Item_View_Set_Cell (Self : Integer; Item : Integer; Column : Integer; Text : String) is
      procedure C_Item_View_Set_Cell (Self : int; Item : int; Column : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_item_view_set_cell";
   begin
      C_Item_View_Set_Cell (int (Self), int (Item), int (Column), To_C (Text));
   end Item_View_Set_Cell;

   function Item_View_Selected (Self : Integer) return Integer is
      function C_Item_View_Selected (Self : int) return int
        with Import, Convention => C, External_Name => "neogfx_item_view_selected";
   begin
      return Integer (C_Item_View_Selected (int (Self)));
   end Item_View_Selected;

   procedure Item_View_Set_Selected (Self : Integer; Selected : Integer) is
      procedure C_Item_View_Set_Selected (Self : int; Selected : int)
        with Import, Convention => C, External_Name => "neogfx_item_view_set_selected";
   begin
      C_Item_View_Set_Selected (int (Self), int (Selected));
   end Item_View_Set_Selected;

   procedure Item_View_Set_Column_Editable (Self : Integer; Column : Integer; Editable : Boolean) is
      procedure C_Item_View_Set_Column_Editable (Self : int; Column : int; Editable : int)
        with Import, Convention => C, External_Name => "neogfx_item_view_set_column_editable";
   begin
      C_Item_View_Set_Column_Editable (int (Self), int (Column), Boolean'Pos (Editable));
   end Item_View_Set_Column_Editable;

   function Tree_View_Add_Child (Self : Integer; Item : Integer; Text : String) return Integer is
      function C_Tree_View_Add_Child (Self : int; Item : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_tree_view_add_child";
   begin
      return Integer (C_Tree_View_Add_Child (int (Self), int (Item), To_C (Text)));
   end Tree_View_Add_Child;

   procedure Tree_View_Expand (Self : Integer; Item : Integer; Expanded : Boolean) is
      procedure C_Tree_View_Expand (Self : int; Item : int; Expanded : int)
        with Import, Convention => C, External_Name => "neogfx_tree_view_expand";
   begin
      C_Tree_View_Expand (int (Self), int (Item), Boolean'Pos (Expanded));
   end Tree_View_Expand;

   function Font_Widget_New (Parent : Integer) return Integer is
      function C_Font_Widget_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_font_widget_new";
   begin
      return Integer (C_Font_Widget_New (int (Parent)));
   end Font_Widget_New;

   procedure Font_Widget_Select (Self : Integer; Family : String; Size : Long_Float; Style : String := "") is
      procedure C_Font_Widget_Select (Self : int; Family : char_array; Size : double; Style : char_array)
        with Import, Convention => C, External_Name => "neogfx_font_widget_select";
   begin
      C_Font_Widget_Select (int (Self), To_C (Family), double (Size), To_C (Style));
   end Font_Widget_Select;

   function Gradient_Widget_New (Parent : Integer; Colors : String) return Integer is
      function C_Gradient_Widget_New (Parent : int; Colors : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_gradient_widget_new";
   begin
      return Integer (C_Gradient_Widget_New (int (Parent), To_C (Colors)));
   end Gradient_Widget_New;

   function Gradient_Widget_Colors (Self : Integer) return String is
      function C_Gradient_Widget_Colors (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_gradient_widget_colors";
   begin
      return Value (C_Gradient_Widget_Colors (int (Self)));
   end Gradient_Widget_Colors;

   procedure Gradient_Widget_Set_Colors (Self : Integer; Colors : String) is
      procedure C_Gradient_Widget_Set_Colors (Self : int; Colors : char_array)
        with Import, Convention => C, External_Name => "neogfx_gradient_widget_set_colors";
   begin
      C_Gradient_Widget_Set_Colors (int (Self), To_C (Colors));
   end Gradient_Widget_Set_Colors;

   function Group_Box_New (Parent : Integer; Text : String := "") return Integer is
      function C_Group_Box_New (Parent : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_group_box_new";
   begin
      return Integer (C_Group_Box_New (int (Parent), To_C (Text)));
   end Group_Box_New;

   function Group_Box_Text (Self : Integer) return String is
      function C_Group_Box_Text (Self : int) return chars_ptr
        with Import, Convention => C, External_Name => "neogfx_c_group_box_text";
   begin
      return Value (C_Group_Box_Text (int (Self)));
   end Group_Box_Text;

   procedure Group_Box_Set_Text (Self : Integer; Text : String) is
      procedure C_Group_Box_Set_Text (Self : int; Text : char_array)
        with Import, Convention => C, External_Name => "neogfx_group_box_set_text";
   begin
      C_Group_Box_Set_Text (int (Self), To_C (Text));
   end Group_Box_Set_Text;

   function Frame_New (Parent : Integer) return Integer is
      function C_Frame_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_frame_new";
   begin
      return Integer (C_Frame_New (int (Parent)));
   end Frame_New;

   function Scroll_Area_New (Parent : Integer) return Integer is
      function C_Scroll_Area_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_scroll_area_new";
   begin
      return Integer (C_Scroll_Area_New (int (Parent)));
   end Scroll_Area_New;

   function Splitter_New (Parent : Integer; Vertical : Boolean := False) return Integer is
      function C_Splitter_New (Parent : int; Vertical : int) return int
        with Import, Convention => C, External_Name => "neogfx_splitter_new";
   begin
      return Integer (C_Splitter_New (int (Parent), Boolean'Pos (Vertical)));
   end Splitter_New;

   function Dock_New (Window : Integer; Area : String; Size : Long_Float) return Integer is
      function C_Dock_New (Window : int; Area : char_array; Size : double) return int
        with Import, Convention => C, External_Name => "neogfx_dock_new";
   begin
      return Integer (C_Dock_New (int (Window), To_C (Area), double (Size)));
   end Dock_New;

   function Dockable_New (Dock : Integer; Title : String) return Integer is
      function C_Dockable_New (Dock : int; Title : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_dockable_new";
   begin
      return Integer (C_Dockable_New (int (Dock), To_C (Title)));
   end Dockable_New;

   function Toolbar_New (Parent : Integer) return Integer is
      function C_Toolbar_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_toolbar_new";
   begin
      return Integer (C_Toolbar_New (int (Parent)));
   end Toolbar_New;

   procedure Toolbar_Add_Action (Self : Integer; Action : Integer) is
      procedure C_Toolbar_Add_Action (Self : int; Action : int)
        with Import, Convention => C, External_Name => "neogfx_toolbar_add_action";
   begin
      C_Toolbar_Add_Action (int (Self), int (Action));
   end Toolbar_Add_Action;

   procedure Toolbar_Add_Separator (Self : Integer) is
      procedure C_Toolbar_Add_Separator (Self : int)
        with Import, Convention => C, External_Name => "neogfx_toolbar_add_separator";
   begin
      C_Toolbar_Add_Separator (int (Self));
   end Toolbar_Add_Separator;

   function Status_Bar_New (Window : Integer) return Integer is
      function C_Status_Bar_New (Window : int) return int
        with Import, Convention => C, External_Name => "neogfx_status_bar_new";
   begin
      return Integer (C_Status_Bar_New (int (Window)));
   end Status_Bar_New;

   procedure Status_Bar_Set_Message (Self : Integer; Message : String) is
      procedure C_Status_Bar_Set_Message (Self : int; Message : char_array)
        with Import, Convention => C, External_Name => "neogfx_status_bar_set_message";
   begin
      C_Status_Bar_Set_Message (int (Self), To_C (Message));
   end Status_Bar_Set_Message;

   function Tab_Container_New (Parent : Integer) return Integer is
      function C_Tab_Container_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_tab_container_new";
   begin
      return Integer (C_Tab_Container_New (int (Parent)));
   end Tab_Container_New;

   function Tab_Page_New (Container : Integer; Text : String) return Integer is
      function C_Tab_Page_New (Container : int; Text : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_tab_page_new";
   begin
      return Integer (C_Tab_Page_New (int (Container), To_C (Text)));
   end Tab_Page_New;

   procedure Tab_Page_Select (Self : Integer) is
      procedure C_Tab_Page_Select (Self : int)
        with Import, Convention => C, External_Name => "neogfx_tab_page_select";
   begin
      C_Tab_Page_Select (int (Self));
   end Tab_Page_Select;

   function Image_New (Parent : Integer; Path : String := "") return Integer is
      function C_Image_New (Parent : int; Path : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_image_new";
   begin
      return Integer (C_Image_New (int (Parent), To_C (Path)));
   end Image_New;

   procedure Image_Set_Path (Self : Integer; Path : String) is
      procedure C_Image_Set_Path (Self : int; Path : char_array)
        with Import, Convention => C, External_Name => "neogfx_image_set_path";
   begin
      C_Image_Set_Path (int (Self), To_C (Path));
   end Image_Set_Path;

   function Graph_New (Parent : Integer) return Integer is
      function C_Graph_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_graph_new";
   begin
      return Integer (C_Graph_New (int (Parent)));
   end Graph_New;

   function Graph_Add_Series (Self : Integer; Name : String; Color : String) return Integer is
      function C_Graph_Add_Series (Self : int; Name : char_array; Color : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_graph_add_series";
   begin
      return Integer (C_Graph_Add_Series (int (Self), To_C (Name), To_C (Color)));
   end Graph_Add_Series;

   procedure Graph_Add_Point (Self : Integer; Series : Integer; X : Long_Float; Y : Long_Float) is
      procedure C_Graph_Add_Point (Self : int; Series : int; X : double; Y : double)
        with Import, Convention => C, External_Name => "neogfx_graph_add_point";
   begin
      C_Graph_Add_Point (int (Self), int (Series), double (X), double (Y));
   end Graph_Add_Point;

   procedure Graph_Clear_Series (Self : Integer; Series : Integer) is
      procedure C_Graph_Clear_Series (Self : int; Series : int)
        with Import, Convention => C, External_Name => "neogfx_graph_clear_series";
   begin
      C_Graph_Clear_Series (int (Self), int (Series));
   end Graph_Clear_Series;

   function Web_View_New (Parent : Integer; Url : String := "") return Integer is
      function C_Web_View_New (Parent : int; Url : char_array) return int
        with Import, Convention => C, External_Name => "neogfx_web_view_new";
   begin
      return Integer (C_Web_View_New (int (Parent), To_C (Url)));
   end Web_View_New;

   procedure Web_View_Load (Self : Integer; Url : String) is
      procedure C_Web_View_Load (Self : int; Url : char_array)
        with Import, Convention => C, External_Name => "neogfx_web_view_load";
   begin
      C_Web_View_Load (int (Self), To_C (Url));
   end Web_View_Load;

   function Canvas_New (Parent : Integer) return Integer is
      function C_Canvas_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_canvas_new";
   begin
      return Integer (C_Canvas_New (int (Parent)));
   end Canvas_New;

   procedure Canvas_Clear (Self : Integer; Color : String) is
      procedure C_Canvas_Clear (Self : int; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_canvas_clear";
   begin
      C_Canvas_Clear (int (Self), To_C (Color));
   end Canvas_Clear;

   procedure Canvas_Draw_Line (Self : Integer; X1 : Long_Float; Y1 : Long_Float; X2 : Long_Float; Y2 : Long_Float; Color : String; Line_Width : Long_Float := 0.0) is
      procedure C_Canvas_Draw_Line (Self : int; X1 : double; Y1 : double; X2 : double; Y2 : double; Color : char_array; Line_Width : double)
        with Import, Convention => C, External_Name => "neogfx_canvas_draw_line";
   begin
      C_Canvas_Draw_Line (int (Self), double (X1), double (Y1), double (X2), double (Y2), To_C (Color), double (Line_Width));
   end Canvas_Draw_Line;

   procedure Canvas_Draw_Rect (Self : Integer; X : Long_Float; Y : Long_Float; Width : Long_Float; Height : Long_Float; Color : String; Line_Width : Long_Float := 0.0) is
      procedure C_Canvas_Draw_Rect (Self : int; X : double; Y : double; Width : double; Height : double; Color : char_array; Line_Width : double)
        with Import, Convention => C, External_Name => "neogfx_canvas_draw_rect";
   begin
      C_Canvas_Draw_Rect (int (Self), double (X), double (Y), double (Width), double (Height), To_C (Color), double (Line_Width));
   end Canvas_Draw_Rect;

   procedure Canvas_Fill_Rect (Self : Integer; X : Long_Float; Y : Long_Float; Width : Long_Float; Height : Long_Float; Color : String) is
      procedure C_Canvas_Fill_Rect (Self : int; X : double; Y : double; Width : double; Height : double; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_canvas_fill_rect";
   begin
      C_Canvas_Fill_Rect (int (Self), double (X), double (Y), double (Width), double (Height), To_C (Color));
   end Canvas_Fill_Rect;

   procedure Canvas_Draw_Circle (Self : Integer; X : Long_Float; Y : Long_Float; Radius : Long_Float; Color : String; Line_Width : Long_Float := 0.0) is
      procedure C_Canvas_Draw_Circle (Self : int; X : double; Y : double; Radius : double; Color : char_array; Line_Width : double)
        with Import, Convention => C, External_Name => "neogfx_canvas_draw_circle";
   begin
      C_Canvas_Draw_Circle (int (Self), double (X), double (Y), double (Radius), To_C (Color), double (Line_Width));
   end Canvas_Draw_Circle;

   procedure Canvas_Fill_Circle (Self : Integer; X : Long_Float; Y : Long_Float; Radius : Long_Float; Color : String) is
      procedure C_Canvas_Fill_Circle (Self : int; X : double; Y : double; Radius : double; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_canvas_fill_circle";
   begin
      C_Canvas_Fill_Circle (int (Self), double (X), double (Y), double (Radius), To_C (Color));
   end Canvas_Fill_Circle;

   procedure Canvas_Fill_Triangle (Self : Integer; X1 : Long_Float; Y1 : Long_Float; X2 : Long_Float; Y2 : Long_Float; X3 : Long_Float; Y3 : Long_Float; Color : String) is
      procedure C_Canvas_Fill_Triangle (Self : int; X1 : double; Y1 : double; X2 : double; Y2 : double; X3 : double; Y3 : double; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_canvas_fill_triangle";
   begin
      C_Canvas_Fill_Triangle (int (Self), double (X1), double (Y1), double (X2), double (Y2), double (X3), double (Y3), To_C (Color));
   end Canvas_Fill_Triangle;

   procedure Canvas_Draw_Text (Self : Integer; X : Long_Float; Y : Long_Float; Text : String; Color : String) is
      procedure C_Canvas_Draw_Text (Self : int; X : double; Y : double; Text : char_array; Color : char_array)
        with Import, Convention => C, External_Name => "neogfx_canvas_draw_text";
   begin
      C_Canvas_Draw_Text (int (Self), double (X), double (Y), To_C (Text), To_C (Color));
   end Canvas_Draw_Text;

   procedure Canvas_Present (Self : Integer) is
      procedure C_Canvas_Present (Self : int)
        with Import, Convention => C, External_Name => "neogfx_canvas_present";
   begin
      C_Canvas_Present (int (Self));
   end Canvas_Present;

   function Scene_New (Parent : Integer) return Integer is
      function C_Scene_New (Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_scene_new";
   begin
      return Integer (C_Scene_New (int (Parent)));
   end Scene_New;

   function Scene_Add_Node (Self : Integer; Parent : Integer := 0) return Integer is
      function C_Scene_Add_Node (Self : int; Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_scene_add_node";
   begin
      return Integer (C_Scene_Add_Node (int (Self), int (Parent)));
   end Scene_Add_Node;

   function Scene_Add_Box (Self : Integer; Width : Long_Float; Height : Long_Float; Depth : Long_Float; Colors : String; Parent : Integer := 0) return Integer is
      function C_Scene_Add_Box (Self : int; Width : double; Height : double; Depth : double; Colors : char_array; Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_scene_add_box";
   begin
      return Integer (C_Scene_Add_Box (int (Self), double (Width), double (Height), double (Depth), To_C (Colors), int (Parent)));
   end Scene_Add_Box;

   function Scene_Add_Model (Self : Integer; Path : String; Parent : Integer := 0) return Integer is
      function C_Scene_Add_Model (Self : int; Path : char_array; Parent : int) return int
        with Import, Convention => C, External_Name => "neogfx_scene_add_model";
   begin
      return Integer (C_Scene_Add_Model (int (Self), To_C (Path), int (Parent)));
   end Scene_Add_Model;

   procedure Scene_Set_Position (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float) is
      procedure C_Scene_Set_Position (Self : int; Node : int; X : double; Y : double; Z : double)
        with Import, Convention => C, External_Name => "neogfx_scene_set_position";
   begin
      C_Scene_Set_Position (int (Self), int (Node), double (X), double (Y), double (Z));
   end Scene_Set_Position;

   procedure Scene_Set_Rotation (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float) is
      procedure C_Scene_Set_Rotation (Self : int; Node : int; X : double; Y : double; Z : double)
        with Import, Convention => C, External_Name => "neogfx_scene_set_rotation";
   begin
      C_Scene_Set_Rotation (int (Self), int (Node), double (X), double (Y), double (Z));
   end Scene_Set_Rotation;

   procedure Scene_Set_Scale (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float) is
      procedure C_Scene_Set_Scale (Self : int; Node : int; X : double; Y : double; Z : double)
        with Import, Convention => C, External_Name => "neogfx_scene_set_scale";
   begin
      C_Scene_Set_Scale (int (Self), int (Node), double (X), double (Y), double (Z));
   end Scene_Set_Scale;

   procedure Scene_Set_Spin (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float) is
      procedure C_Scene_Set_Spin (Self : int; Node : int; X : double; Y : double; Z : double)
        with Import, Convention => C, External_Name => "neogfx_scene_set_spin";
   begin
      C_Scene_Set_Spin (int (Self), int (Node), double (X), double (Y), double (Z));
   end Scene_Set_Spin;

   procedure Scene_Set_Camera (Self : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float; Target_X : Long_Float := 0.0; Target_Y : Long_Float := 0.0; Target_Z : Long_Float := 0.0) is
      procedure C_Scene_Set_Camera (Self : int; X : double; Y : double; Z : double; Target_X : double; Target_Y : double; Target_Z : double)
        with Import, Convention => C, External_Name => "neogfx_scene_set_camera";
   begin
      C_Scene_Set_Camera (int (Self), double (X), double (Y), double (Z), double (Target_X), double (Target_Y), double (Target_Z));
   end Scene_Set_Camera;

   procedure Scene_Set_Light (Self : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float) is
      procedure C_Scene_Set_Light (Self : int; X : double; Y : double; Z : double)
        with Import, Convention => C, External_Name => "neogfx_scene_set_light";
   begin
      C_Scene_Set_Light (int (Self), double (X), double (Y), double (Z));
   end Scene_Set_Light;

   procedure Scene_Set_Lighting (Self : Integer; Lighting : Boolean) is
      procedure C_Scene_Set_Lighting (Self : int; Lighting : int)
        with Import, Convention => C, External_Name => "neogfx_scene_set_lighting";
   begin
      C_Scene_Set_Lighting (int (Self), Boolean'Pos (Lighting));
   end Scene_Set_Lighting;

end Neogfx;

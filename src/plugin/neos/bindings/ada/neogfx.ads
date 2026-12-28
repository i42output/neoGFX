-- neogfx.ads
--
-- neogfx C++ App/Game Engine
-- Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.
--
-- Made by tools/generate_bindings.py from src/api.def: do not edit.
--
-- neoGFX for Ada programs run by neos (the neoGFX neos runtime plugin, neos.runtime.neogfx).
-- The program must be linked with the plugin: neos --plugin neogfx program.adb (see README.md)

package Neogfx is

   -- The plugin's version.
   function Version return String;

   -- Start neoGFX: the app's name and its command line options, separated by spaces (e.g. "--gl", "--software"). Optional: neoGFX starts
   -- when it is first used. In a neoGFX app that runs the program the app is the one there is, and this does nothing.
   procedure Init (Name : String := ""; Options : String := "");

   -- Whether a neoGFX app is running the program (its windows are then the app's).
   function Hosted return Boolean;

   -- Run until the program's windows have all been closed, or quit is called, calling the events' handlers. The result is quit's code.
   function Exec return Integer;

   -- End exec.
   procedure Quit (Code : Integer := 0);

   -- Call the handlers of the events that have happened, first waiting (up to timeout milliseconds) for one if there is none. False when
   -- exec would end.
   function Process_Events (Timeout : Integer := 0) return Boolean;

   -- Take the next event of those listened to (see object_listen), waiting (up to timeout milliseconds; -1: until there is one, or exec
   -- would end) if there is none. True if there was one: event_object, event_name, ... describe it.
   function Next_Event (Timeout : Integer := 0) return Boolean;

   -- Whether the program has windows open and quit has not been called (what ends exec).
   function Running return Boolean;

   -- The event being handled: the object whose it is.
   function Event_Object return Integer;

   -- The event being handled: its name (e.g. "clicked").
   function Event_Name return String;

   -- The event being handled: its number (its first parameter that is a number or a bool; 0 if none).
   function Event_Value return Long_Float;

   -- The event being handled: its text (its first parameter that is a string; "" if none).
   function Event_Text return String;

   -- The event being handled: its first parameter (e.g. a mouse event's x).
   function Event_X return Long_Float;

   -- The event being handled: its second parameter (e.g. a mouse event's y).
   function Event_Y return Long_Float;

   -- The event being handled: its third parameter (e.g. a mouse event's button: 1 left, 2 right, 4 middle).
   function Event_Z return Long_Float;

   -- The seconds since the plugin was loaded.
   function Time return Long_Float;

   -- Show a message and wait for it to be dismissed.
   procedure Message_Box (Title : String; Text : String);

   -- Ask a yes or no question: true if yes.
   function Question (Title : String; Text : String) return Boolean;

   -- Ask for a file to open: its path ("" if cancelled).
   function Open_File (Title : String := "") return String;

   -- Ask for a file to save to: its path ("" if cancelled).
   function Save_File (Title : String := "") return String;

   -- Ask for a folder: its path ("" if cancelled).
   function Choose_Folder (Title : String := "") return String;

   -- Ask for a colour, starting with color: "#RRGGBB" ("" if cancelled).
   function Choose_Color (Color : String := "") return String;

   -- Ask for a font: its family, size and style, separated by commas ("" if cancelled).
   function Choose_Font return String;

   -- Destroy the object, and those in it.
   procedure Object_Destroy (Self : Integer);

   -- Whether the object exists.
   function Object_Exists (Self : Integer) return Boolean;

   -- Queue an event of the object's for next_event.
   procedure Object_Listen (Self : Integer; Event : String);

   -- Call a function of the program's by its name (with no arguments: see event_value, ...) when an event of the object's happens. The
   -- program must be a linked one (see bindings/README.md).
   procedure Object_On_Call (Self : Integer; Event : String; Function_Name : String);

   -- A timer that ticks (its event: tick) every interval milliseconds.
   function Timer_New (Interval : Integer) return Integer;

   procedure Timer_Start (Self : Integer);

   procedure Timer_Stop (Self : Integer);

   -- A menu: of a window's menu bar, or in another menu.
   function Menu_New (Parent : Integer; Title : String) return Integer;

   procedure Menu_Add_Separator (Self : Integer);

   -- A menu that is shown when the widget is clicked with the right mouse button.
   function Context_Menu_New (Widget : Integer) return Integer;

   -- Something to do (its event: triggered): an item of a menu, or a button of a toolbar.
   function Action_New (Parent : Integer; Text : String; Image : String := "") return Integer;

   function Action_Enabled (Self : Integer) return Boolean;

   procedure Action_Set_Enabled (Self : Integer; Enabled : Boolean);

   procedure Layout_Set_Spacing (Self : Integer; X : Long_Float; Y : Long_Float);

   -- The space around the layout's contents.
   procedure Layout_Set_Padding (Self : Integer; Left : Long_Float; Top : Long_Float; Right : Long_Float; Bottom : Long_Float);

   -- Add a space that takes up what is left over.
   procedure Layout_Add_Spacer (Self : Integer);

   -- Layouts: in a window, a group box, a tab page, another widget or another layout.
   function Vertical_Layout_New (Parent : Integer) return Integer;

   function Horizontal_Layout_New (Parent : Integer) return Integer;

   -- Its cells are filled along each row in turn.
   function Grid_Layout_New (Parent : Integer; Rows : Integer; Columns : Integer) return Integer;

   function Flow_Layout_New (Parent : Integer) return Integer;

   -- Each of its contents fills it: those that are visible are drawn over each other.
   function Stack_Layout_New (Parent : Integer) return Integer;

   -- A layout with an area on each side and one in the centre.
   function Border_Layout_New (Parent : Integer) return Integer;

   -- An area of a border layout: "top", "left", "center", "right" or "bottom".
   function Border_Area_New (Border_Layout : Integer; Position : String) return Integer;

   function Widget_Visible (Self : Integer) return Boolean;

   procedure Widget_Set_Visible (Self : Integer; Visible : Boolean);

   function Widget_Enabled (Self : Integer) return Boolean;

   procedure Widget_Set_Enabled (Self : Integer; Enabled : Boolean);

   function Widget_Width (Self : Integer) return Long_Float;

   function Widget_Height (Self : Integer) return Long_Float;

   function Widget_Opacity (Self : Integer) return Long_Float;

   procedure Widget_Set_Opacity (Self : Integer; Opacity : Long_Float);

   procedure Widget_Set_Minimum_Size (Self : Integer; Width : Long_Float; Height : Long_Float);

   procedure Widget_Set_Maximum_Size (Self : Integer; Width : Long_Float; Height : Long_Float);

   procedure Widget_Set_Fixed_Size (Self : Integer; Width : Long_Float; Height : Long_Float);

   -- How much of the space left over the widget takes, relative to those beside it.
   procedure Widget_Set_Weight (Self : Integer; Horizontal : Long_Float; Vertical : Long_Float);

   -- Colours are "#RRGGBB", "#RRGGBBAA" or names (e.g. "Orange").
   procedure Widget_Set_Background_Color (Self : Integer; Color : String);

   procedure Widget_Set_Foreground_Color (Self : Integer; Color : String);

   -- A font: its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
   procedure Widget_Set_Font (Self : Integer; Family : String; Size : Long_Float; Style : String := "");

   procedure Widget_Focus (Self : Integer);

   function Window_New (Title : String; Width : Long_Float := 0.0; Height : Long_Float := 0.0) return Integer;

   function Window_Title (Self : Integer) return String;

   procedure Window_Set_Title (Self : Integer; Title : String);

   function Window_Is_Open (Self : Integer) return Boolean;

   procedure Window_Close (Self : Integer);

   -- A dialog, of the window parent (0: none). buttons: those of its button box, separated by commas ("ok", "cancel", "yes", "no",
   -- "close", "apply").
   function Dialog_New (Parent : Integer; Title : String; Width : Long_Float; Height : Long_Float; Buttons : String := "") return Integer;

   -- Show the dialog and wait for it, calling the events' handlers: true if it was accepted (e.g. with its OK button).
   function Dialog_Run (Self : Integer) return Boolean;

   procedure Dialog_Accept (Self : Integer);

   procedure Dialog_Reject (Self : Integer);

   function Label_New (Parent : Integer; Text : String := "") return Integer;

   function Label_Text (Self : Integer) return String;

   procedure Label_Set_Text (Self : Integer; Text : String);

   procedure Label_Set_Image (Self : Integer; Path : String);

   -- Text alone (a label is text and a picture).
   function Text_Widget_New (Parent : Integer; Text : String := "") return Integer;

   function Text_Widget_Text (Self : Integer) return String;

   procedure Text_Widget_Set_Text (Self : Integer; Text : String);

   function Push_Button_New (Parent : Integer; Text : String := "") return Integer;

   function Check_Box_New (Parent : Integer; Text : String := ""; Checked : Boolean := False) return Integer;

   function Radio_Button_New (Parent : Integer; Text : String := ""; Checked : Boolean := False) return Integer;

   function Button_Text (Self : Integer) return String;

   procedure Button_Set_Text (Self : Integer; Text : String);

   function Button_Checked (Self : Integer) return Boolean;

   procedure Button_Set_Checked (Self : Integer; Checked : Boolean);

   procedure Button_Set_Image (Self : Integer; Path : String);

   -- A button that can flash.
   function Flashing_Button_New (Parent : Integer; Text : String) return Integer;

   function Flashing_Button_Blinking (Self : Integer) return Boolean;

   procedure Flashing_Button_Set_Blinking (Self : Integer; Blinking : Boolean);

   -- A button that shows a colour, and asks for another when it is clicked.
   function Color_Widget_New (Parent : Integer; Color : String) return Integer;

   function Color_Widget_Color (Self : Integer) return String;

   procedure Color_Widget_Set_Color (Self : Integer; Color : String);

   function Slider_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer;

   function Slider_Value (Self : Integer) return Long_Float;

   procedure Slider_Set_Value (Self : Integer; Value : Long_Float);

   procedure Slider_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float);

   procedure Slider_Set_Step (Self : Integer; Step : Long_Float);

   function Spin_Box_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer;

   function Spin_Box_Value (Self : Integer) return Long_Float;

   procedure Spin_Box_Set_Value (Self : Integer; Value : Long_Float);

   procedure Spin_Box_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float);

   procedure Spin_Box_Set_Step (Self : Integer; Step : Long_Float);

   -- A slider and a spin box with the same value.
   function Slider_Box_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer;

   function Slider_Box_Value (Self : Integer) return Long_Float;

   procedure Slider_Box_Set_Value (Self : Integer; Value : Long_Float);

   procedure Slider_Box_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float);

   procedure Slider_Box_Set_Step (Self : Integer; Step : Long_Float);

   function Progress_Bar_New (Parent : Integer; Minimum : Long_Float; Maximum : Long_Float; Value : Long_Float := 0.0) return Integer;

   function Progress_Bar_Value (Self : Integer) return Long_Float;

   procedure Progress_Bar_Set_Value (Self : Integer; Value : Long_Float);

   procedure Progress_Bar_Set_Range (Self : Integer; Minimum : Long_Float; Maximum : Long_Float);

   function Text_Edit_New (Parent : Integer; Text : String := "") return Integer;

   function Line_Edit_New (Parent : Integer; Text : String := "") return Integer;

   function Text_Edit_Text (Self : Integer) return String;

   procedure Text_Edit_Set_Text (Self : Integer; Text : String);

   function Text_Edit_Read_Only (Self : Integer) return Boolean;

   procedure Text_Edit_Set_Read_Only (Self : Integer; Read_Only : Boolean);

   -- A line edit with a label and a hint.
   function Text_Field_New (Parent : Integer; Label : String; Hint : String := "") return Integer;

   function Text_Field_Text (Self : Integer) return String;

   procedure Text_Field_Set_Text (Self : Integer; Text : String);

   -- A terminal: what is typed in it is its event input; what is output to it can have ANSI escape sequences.
   function Terminal_New (Parent : Integer) return Integer;

   procedure Terminal_Output (Self : Integer; Text : String);

   function Drop_List_New (Parent : Integer) return Integer;

   procedure Drop_List_Add_Item (Self : Integer; Text : String);

   procedure Drop_List_Clear (Self : Integer);

   function Drop_List_Count (Self : Integer) return Integer;

   -- The index of the item selected (-1: none).
   function Drop_List_Selected (Self : Integer) return Integer;

   procedure Drop_List_Set_Selected (Self : Integer; Selected : Integer);

   -- Views of items (-1: no item). A list's or a table's item is its row; a tree's is a number that stays the item's.
   function List_View_New (Parent : Integer) return Integer;

   -- A table: its columns' names, separated by commas.
   function Table_View_New (Parent : Integer; Columns : String) return Integer;

   function Tree_View_New (Parent : Integer) return Integer;

   -- Add an item, at the end: its text, or that of its cells separated by tabs. The result is the item.
   function Item_View_Add_Item (Self : Integer; Text : String) return Integer;

   procedure Item_View_Remove_Item (Self : Integer; Item : Integer);

   procedure Item_View_Clear (Self : Integer);

   function Item_View_Count (Self : Integer) return Integer;

   function Item_View_Cell (Self : Integer; Item : Integer; Column : Integer) return String;

   procedure Item_View_Set_Cell (Self : Integer; Item : Integer; Column : Integer; Text : String);

   function Item_View_Selected (Self : Integer) return Integer;

   procedure Item_View_Set_Selected (Self : Integer; Selected : Integer);

   -- Whether the cells of a column can be edited.
   procedure Item_View_Set_Column_Editable (Self : Integer; Column : Integer; Editable : Boolean);

   -- Add an item in another.
   function Tree_View_Add_Child (Self : Integer; Item : Integer; Text : String) return Integer;

   procedure Tree_View_Expand (Self : Integer; Item : Integer; Expanded : Boolean);

   -- A font chooser. A font is its family, its size (points) and its style ("bold", "italic", "bold italic" or "").
   function Font_Widget_New (Parent : Integer) return Integer;

   procedure Font_Widget_Select (Self : Integer; Family : String; Size : Long_Float; Style : String := "");

   -- A gradient editor: the gradient's colours, separated by commas.
   function Gradient_Widget_New (Parent : Integer; Colors : String) return Integer;

   function Gradient_Widget_Colors (Self : Integer) return String;

   procedure Gradient_Widget_Set_Colors (Self : Integer; Colors : String);

   function Group_Box_New (Parent : Integer; Text : String := "") return Integer;

   function Group_Box_Text (Self : Integer) return String;

   procedure Group_Box_Set_Text (Self : Integer; Text : String);

   -- A frame around what is put in it.
   function Frame_New (Parent : Integer) return Integer;

   -- What is put in it scrolls, if it does not fit.
   function Scroll_Area_New (Parent : Integer) return Integer;

   -- What is put in it is resized by dragging what separates it.
   function Splitter_New (Parent : Integer; Vertical : Boolean := False) return Integer;

   -- A dock, at an edge of a window ("left", "right", "top" or "bottom"): its width (or height).
   function Dock_New (Window : Integer; Area : String; Size : Long_Float) return Integer;

   -- What is put in a dock: it can be dragged to another, or out of them all.
   function Dockable_New (Dock : Integer; Title : String) return Integer;

   -- A toolbar: in a window it is under the menu bar. Its buttons are actions (see action_new).
   function Toolbar_New (Parent : Integer) return Integer;

   -- Add a button for a menu's action.
   procedure Toolbar_Add_Action (Self : Integer; Action : Integer);

   procedure Toolbar_Add_Separator (Self : Integer);

   -- A window's status bar.
   function Status_Bar_New (Window : Integer) return Integer;

   -- Its message ("": none).
   procedure Status_Bar_Set_Message (Self : Integer; Message : String);

   function Tab_Container_New (Parent : Integer) return Integer;

   function Tab_Page_New (Container : Integer; Text : String) return Integer;

   procedure Tab_Page_Select (Self : Integer);

   -- A picture: the path of a PNG or JPEG file.
   function Image_New (Parent : Integer; Path : String := "") return Integer;

   procedure Image_Set_Path (Self : Integer; Path : String);

   -- A line graph.
   function Graph_New (Parent : Integer) return Integer;

   -- Add a series: its name and its colour. The result is the series.
   function Graph_Add_Series (Self : Integer; Name : String; Color : String) return Integer;

   procedure Graph_Add_Point (Self : Integer; Series : Integer; X : Long_Float; Y : Long_Float);

   procedure Graph_Clear_Series (Self : Integer; Series : Integer);

   -- A web page (needs neoGFX's web_view plugin).
   function Web_View_New (Parent : Integer; Url : String := "") return Integer;

   procedure Web_View_Load (Self : Integer; Url : String);

   -- A canvas to draw on. What is drawn is kept: clear starts a new picture, the draw_ and fill_ functions add to it, and present shows it.
   function Canvas_New (Parent : Integer) return Integer;

   procedure Canvas_Clear (Self : Integer; Color : String);

   procedure Canvas_Draw_Line (Self : Integer; X1 : Long_Float; Y1 : Long_Float; X2 : Long_Float; Y2 : Long_Float; Color : String; Line_Width : Long_Float := 0.0);

   procedure Canvas_Draw_Rect (Self : Integer; X : Long_Float; Y : Long_Float; Width : Long_Float; Height : Long_Float; Color : String; Line_Width : Long_Float := 0.0);

   procedure Canvas_Fill_Rect (Self : Integer; X : Long_Float; Y : Long_Float; Width : Long_Float; Height : Long_Float; Color : String);

   procedure Canvas_Draw_Circle (Self : Integer; X : Long_Float; Y : Long_Float; Radius : Long_Float; Color : String; Line_Width : Long_Float := 0.0);

   procedure Canvas_Fill_Circle (Self : Integer; X : Long_Float; Y : Long_Float; Radius : Long_Float; Color : String);

   procedure Canvas_Fill_Triangle (Self : Integer; X1 : Long_Float; Y1 : Long_Float; X2 : Long_Float; Y2 : Long_Float; X3 : Long_Float; Y3 : Long_Float; Color : String);

   procedure Canvas_Draw_Text (Self : Integer; X : Long_Float; Y : Long_Float; Text : String; Color : String);

   procedure Canvas_Present (Self : Integer);

   -- A canvas that shows a 3D scene of nodes: x right, y up, z towards the viewer. The left mouse button orbits the camera, the right one
   -- pans it and the wheel moves it in and out.
   function Scene_New (Parent : Integer) return Integer;

   -- Add an empty node (to turn or move others by), in the node parent (0: none). The result is the node.
   function Scene_Add_Node (Self : Integer; Parent : Integer := 0) return Integer;

   -- Add a box, in the node parent (0: none): its colour, or those of its six faces (+x, -x, +y, -y, +z, -z) separated by commas. The
   -- result is its node.
   function Scene_Add_Box (Self : Integer; Width : Long_Float; Height : Long_Float; Depth : Long_Float; Colors : String; Parent : Integer := 0) return Integer;

   -- Add a glTF file's (.gltf, .glb) scene, in the node parent (0: none). The result is its node.
   function Scene_Add_Model (Self : Integer; Path : String; Parent : Integer := 0) return Integer;

   procedure Scene_Set_Position (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float);

   -- Turn a node: about x, then y, then z (radians).
   procedure Scene_Set_Rotation (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float);

   procedure Scene_Set_Scale (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float);

   -- Keep a node turning, about each axis (radians a second; all 0: stop), with no more to do.
   procedure Scene_Set_Spin (Self : Integer; Node : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float);

   -- Where the camera is, and what it looks at.
   procedure Scene_Set_Camera (Self : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float; Target_X : Long_Float := 0.0; Target_Y : Long_Float := 0.0; Target_Z : Long_Float := 0.0);

   -- The direction towards the light.
   procedure Scene_Set_Light (Self : Integer; X : Long_Float; Y : Long_Float; Z : Long_Float);

   procedure Scene_Set_Lighting (Self : Integer; Lighting : Boolean);

end Neogfx;

--  cube.adb
--  neoGFX from Ada, run by neos:
--
--    neos --plugin neogfx cube.adb

with Ada.Text_IO; use Ada.Text_IO;
with Neogfx;      use Neogfx;

procedure Cube is
   Window : constant Integer := Window_New ("neoGFX from Ada", 560.0, 480.0);
   Layout : constant Integer := Vertical_Layout_New (Window);
   Scene  : constant Integer := Scene_New (Layout);
   Box    : constant Integer := Scene_Add_Box (Scene, 1.5, 1.5, 1.5,
     "Crimson, Orange, Gold, SeaGreen, DodgerBlue, MediumOrchid");
   Row       : constant Integer := Horizontal_Layout_New (Layout);
   Caption   : constant Integer := Label_New (Row, "Speed");
   Speed     : constant Integer := Slider_New (Row, 0.0, 5.0, 1.0);
   Reverser  : constant Integer := Push_Button_New (Row, "Reverse");
   Direction : Long_Float := 1.0;

   procedure Spin is
      Rate : constant Long_Float := Slider_Value (Speed) * Direction;
   begin
      Scene_Set_Spin (Scene, Box, 0.6 * Rate, Rate, 0.0);
   end Spin;
begin
   Scene_Set_Camera (Scene, 2.0, 2.0, 4.0);
   Object_Listen (Speed, "value_changed");
   Object_Listen (Reverser, "clicked");
   Object_Listen (Window, "closed");
   Spin;
   while Next_Event (-1) loop
      if Event_Object = Reverser then
         Direction := -Direction;
         Put_Line ("reversed (" & Event_Name & ")");
      end if;
      Spin;
   end loop;
   Put_Line ("finished");
end Cube;

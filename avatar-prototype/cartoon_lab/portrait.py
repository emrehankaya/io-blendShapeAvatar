from beside import *
h=Hero(ROOT/"out/mac_app/avatars/IMG_1183_own_teeth/avatar")
W=[{}, {"mouthSmileLeft":.45,"mouthSmileRight":.38,"cheekSquintLeft":.3,"cheekSquintRight":.3,"browOuterUpLeft":.25}]
px=h.scene("portre",poses=W,heads=[(0,0,0),(-9,-1,3)]).draw([(24,1.22,.005),(-14,1.22,.005)],(1000,1120),over=2); save(px,"portre.jpg",2)

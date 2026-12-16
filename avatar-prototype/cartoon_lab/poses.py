from character import *
h=Hero(ROOT/"out/mac_app/avatars/IMG_1183_own_teeth/avatar")
W=[{}, {"mouthSmileLeft":.8,"mouthSmileRight":.8,"cheekSquintLeft":.5,"cheekSquintRight":.5,"mouthUpperUpLeft":.25,"mouthUpperUpRight":.25,"jawOpen":.08}, {"jawOpen":.55,"browInnerUp":.7,"browOuterUpLeft":.6,"browOuterUpRight":.6,"eyeWideLeft":.6,"eyeWideRight":.6},
 {"eyeBlinkLeft":1,"eyeBlinkRight":1}, {"browDownLeft":.9,"browDownRight":.9,"noseSneerLeft":.5,"noseSneerRight":.5,"mouthFrownLeft":.4,"mouthFrownRight":.4,"eyeSquintLeft":.5,"eyeSquintRight":.5}, {"mouthPucker":.8,"eyeLookOutLeft":.7,"eyeLookInRight":.7}]
px=h.scene("poses",poses=W).draw([(8,.95,.015)]*6,(760,860)); save(px,"ifadeler.jpg",3)
px=h.scene("hero").draw([VIEWS[k] for k in ("front","three","side","left","close","back")],(800,900)); save(px,"hero.jpg",3)

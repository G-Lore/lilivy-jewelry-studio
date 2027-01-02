// SPDX-License-Identifier: GPL-3.0-or-later
// Positions in model space, which is world space until objects carry a
// placement of their own. Both of the viewport's passes use this stage.
#version 450 core

layout(location = 0) in vec3 position;

layout(location = 0) uniform mat4 model_view;
layout(location = 1) uniform mat4 projection;
// How far what is drawn is moved across the view, whose sides are 2 long:
// nothing, but for the outline of a curve.
layout(location = 3) uniform vec2 shift;

// The position in eye space, from which the shaded pass derives each
// triangle's normal.
out vec3 eye_position;

void main() {
    vec4 eye = model_view * vec4(position, 1.0);
    eye_position = eye.xyz;
    gl_Position = projection * eye;
    gl_Position.xy += shift * gl_Position.w;
}

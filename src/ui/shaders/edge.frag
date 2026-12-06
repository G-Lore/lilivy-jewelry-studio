// SPDX-License-Identifier: GPL-3.0-or-later
// The borders of the faces, in one flat colour.
#version 450 core

layout(location = 2) uniform vec3 colour;

out vec4 fragment;

void main() { fragment = vec4(colour, 1.0); }

// SPDX-License-Identifier: GPL-3.0-or-later
// Flat shading under a headlight: each triangle's normal comes from the
// screen-space derivatives of its eye-space position, so it is the face's
// own, whatever normals the mesh carries, and a face square to the line of
// sight is the brightest.
#version 450 core

in vec3 eye_position;

layout(location = 2) uniform vec3 colour;

out vec4 fragment;

const float ambient = 0.3;

void main() {
    vec3 normal = normalize(cross(dFdx(eye_position), dFdy(eye_position)));
    float light = ambient + (1.0 - ambient) * abs(normal.z);
    fragment = vec4(colour * light, 1.0);
}

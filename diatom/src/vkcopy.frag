#version 450
/* A core's image over the frame's w x h, opaque (src/vkcopy.h). scale is
 * 1/w and 1/h, and flip 1 where the port reads the frame bottom row first. */
layout(set = 0, binding = 0) uniform sampler2D frame;
layout(push_constant) uniform Size { vec2 scale; float flip; } size;
layout(location = 0) out vec4 colour;
void main()
{
	vec2 at = gl_FragCoord.xy * size.scale;
	at.y = mix(at.y, 1.0 - at.y, size.flip);
	colour = vec4(textureLod(frame, at, 0.0).rgb, 1.0);
}

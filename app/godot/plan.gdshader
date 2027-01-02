shader_type canvas_item;
// Draws the Plan. Each corner of a stroke lies on its line, and UV leads from there to the edge of
// the stroke, in metres. A stroke thinner than a pixel is drawn a pixel wide and fainter instead, as
// the library does in its pictures, so that it doesn't break up into dashes.

// How many pixels of the screen a metre has.
uniform float px_per_m = 1.0;

void vertex() {
	float half_m = length(UV);
	if (half_m > 0.0) {
		float half_px = half_m * px_per_m;
		float shown_px = max(half_px, 0.5);
		VERTEX += UV * shown_px / half_px;
		COLOR.a *= half_px / shown_px;
	}
}

// Which way the track looks at a place: as rounded as its corners say, but never far from how the triangle itself lies. Where a
// wall stands on the ground the corners' directions are between the two, and may point into the rock: rays would start behind it.
vec3 facing_(vec3 at, vec3 round, vec3 dx, vec3 dy)
{
	vec3 flat_ = normalize(cross(dx, dy));
	if(dot(flat_, at) > 0.0)
		flat_ = -flat_;
	if(dot(round, round) <= 0.01)
		return flat_;
	vec3 n = normalize(round);
	float with = dot(n, flat_);
	if(with < -0.5)
	{
		n = -n;
		with = -with;
	}
	return with >= 0.5 ? n : normalize(n + flat_ * (0.58 - with));
}

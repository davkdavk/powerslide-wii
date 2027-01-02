#extension GL_EXT_ray_query : require
layout(set = 0, binding = 3) uniform accelerationStructureEXT u_world;

// The texture's own alpha decides whether a ray goes through a tree's leaves.
bool solid(Things things, rayQueryEXT q)
{
	Thing t = things.t[rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionGeometryIndexEXT(q, false)];
	int p = rayQueryGetIntersectionPrimitiveIndexEXT(q, false) * 3;
	vec2 b = rayQueryGetIntersectionBarycentricsEXT(q, false);
	vec2 at = t.corners.c[t.indices.i[p]].place * (1.0 - b.x - b.y) + t.corners.c[t.indices.i[p + 1]].place * b.x + t.corners.c[t.indices.i[p + 2]].place * b.y;
	return textureLod(u_pictures[nonuniformEXT(t.picture)], at, 0.0).a > 0.5;
}

// Whether anything is in the way at all, which is found sooner than what comes first.
bool shut(Things things, vec3 from, vec3 way, float near, float far, uint what)
{
	rayQueryEXT q;
	rayQueryInitializeEXT(q, u_world, gl_RayFlagsTerminateOnFirstHitEXT, what, from, near, way, far);
	while(rayQueryProceedEXT(q))
		if(rayQueryGetIntersectionTypeEXT(q, false) == gl_RayQueryCandidateIntersectionTriangleEXT && solid(things, q))
			rayQueryConfirmIntersectionEXT(q);
	return rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}

// How far away the first thing in the way is; 1e10 if there is none. what: 1 the track, 2 cars, 4 the sky.
float blocked(Things things, vec3 from, vec3 way, float near, float far, uint what)
{
	rayQueryEXT q;
	rayQueryInitializeEXT(q, u_world, what == 1 ? gl_RayFlagsNoneEXT : gl_RayFlagsTerminateOnFirstHitEXT, what, from, near, way, far);
	while(rayQueryProceedEXT(q))
		if(rayQueryGetIntersectionTypeEXT(q, false) == gl_RayQueryCandidateIntersectionTriangleEXT && solid(things, q))
			rayQueryConfirmIntersectionEXT(q);
	return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1e10 : rayQueryGetIntersectionTEXT(q, true);
}

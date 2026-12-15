vec3 neutralReflection(vec3 c) {
    // Additive blue light on red paint reads as pink. Keep the light, drop most
    // of the hue so the reflection can brighten a body without repainting it.
    float l=dot(c,vec3(.2126,.7152,.0722));
    return mix(vec3(l),c,.30);
}
#ifndef GT2_WEBGL
// Shared by cached and uncached models; colour contains the authored smooth normal.
layout(set=0,binding=8) uniform samplerCube paintStudio;
layout(set=0,binding=9) uniform samplerCube paintCourse;
layout(set=0,binding=12) uniform sampler2DArray nativeEnvironment;
layout(set=0,binding=13) uniform NativeEnvironmentViews {mat4 camera[3];vec4 enabled;vec4 lightDirection;vec4 lightAmbient;vec4 lightDiffuse;vec4 lightSpecular;vec4 stockSky;vec4 courseLight;vec4 courseSpecular;vec4 courseGlare;} nativeViews;
vec3 mirrorSafeEnvironment(vec3 c) {
    if(((pc.options >> 6u) & 3u)<2u)return c;
    // The mirror pass samples the main camera's capture, so its colours are
    // not the mirrored surroundings.
    return neutralReflection(c);
}
vec3 nativeCourseEnvironment(vec3 direction) {
    if(nativeViews.enabled.x<.5)return mirrorSafeEnvironment(textureLod(paintCourse,direction,0).rgb);
    float best=-1e30;vec2 uv=vec2(0);int face=-1;
    for(int i=0;i<3;++i) {
        vec4 p=nativeViews.camera[i]*vec4(direction,0);
        if(p.w>best){best=p.w;uv=.5+.5*p.xy/max(p.w,1e-12);face=i;}
    }
    vec4 local=vec4(0);
    if(best>0.0 && all(greaterThanEqual(uv,vec2(0))) && all(lessThanEqual(uv,vec2(1))))
        local=textureLod(nativeEnvironment,vec3(uv,float(face)),0);
    // The local capture contains scenery on transparent black. Fill only its
    // uncovered directions with the course sky; opaque roofs remain dark.
    vec3 skyColor=nativeViews.stockSky.rgb;
    float luminance=dot(skyColor,vec3(.2126,.7152,.0722));
    vec3 sky=mix(vec3(luminance),skyColor,.12)*nativeViews.stockSky.a*
        mix(.12,1.0,smoothstep(-.1,.25,direction.y));
    return mirrorSafeEnvironment(local.rgb+sky*(1.0-local.a));
}
// GT4 captures nearby scenery on black. GT2's baked diffuse body needs the
// distant sky too. Coverage alpha distinguishes a real black roof/wall from
// empty background, so the sky cannot shine through covered scenery.
vec3 stockCourseEnvironment(vec3 direction) {
    if(nativeViews.enabled.x<.5)return textureLod(paintCourse,direction,0).rgb;
    float best=-1e30;vec2 uv=vec2(0);int face=-1;
    for(int i=0;i<3;++i){
        vec4 p=nativeViews.camera[i]*vec4(direction,0);
        if(p.w>best){best=p.w;uv=.5+.5*p.xy/max(p.w,1e-12);face=i;}
    }
    vec4 local=vec4(0);
    if(best>0.0 && all(greaterThanEqual(uv,vec2(0))) && all(lessThanEqual(uv,vec2(1))))
        local=textureLod(nativeEnvironment,vec3(uv,float(face)),0);
    float horizon=mix(.12,1.0,smoothstep(-.1,.25,direction.y));
    // Distant fill has no local detail. Bound its chroma and energy so a
    // blue sky cannot recolour dark green paint through the additive pass.
    vec3 skyColor=nativeViews.stockSky.rgb;
    float luminance=dot(skyColor,vec3(.2126,.7152,.0722));
    vec3 sky=mix(vec3(luminance),skyColor,.12)*.28*nativeViews.stockSky.a*horizon;
    return mirrorSafeEnvironment(local.rgb+sky*(1.0-local.a));
}
// GT2's original body already contains baked diffuse shading. Its separate
// additive environment pass needs visible coverage even at normal incidence;
// the previous clearcoat multiplier fell to 3.1% there. Native GT4 is unchanged.
vec3 stockPaintClearcoat(vec3 normal,vec3 incident,bool course) {
    vec3 n=normalize(normal),v=normalize(incident),r=reflect(v,n);
    vec3 sampleColor=course?stockCourseEnvironment(r):textureLod(paintStudio,r,.85).rgb;
    vec3 radiance=course?sampleColor:sampleColor*sampleColor*3.0;
    float grazing=1.0-clamp(abs(dot(n,v)),0.0,1.0);
    return radiance*(.38+.22*grazing*grazing);
}
vec3 paintClearcoat(vec3 base,vec3 normal,vec3 incident,bool course,bool glazing) {
    vec3 n=normalize(normal),v=normalize(incident);
    vec3 r=reflect(v,n);
    // A small, filtered probe gives continuous highlights instead of polygon bands.
    vec3 sampleColor=course?nativeCourseEnvironment(r):textureLod(paintStudio,r,.85).rgb;
    vec3 radiance=course?sampleColor:sampleColor*sampleColor*3.0;
    if(glazing)return .125*radiance*(1.0+.75*min(dot(n,v),0.0));
    // Opaque paint has a separate additive coat; the glazing attenuation would
    // suppress it twice and leave authored body panels nearly matte.
    float grazing=1.0-clamp(abs(dot(n,v)),0.0,1.0);
    return radiance*(.38+.22*grazing*grazing);
}

#endif

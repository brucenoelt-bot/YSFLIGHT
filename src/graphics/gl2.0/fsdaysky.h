// Desktop GL2. Draw over the legacy sky only; keep its horizon and ground.
namespace
{
GLuint dayProgram=0;
bool dayFailed=false;
GLfloat dayProjection[16]={},dayView[16]={};

void FsReleaseDaySky()
{
	if(dayProgram) glDeleteProgram(dayProgram);
	dayProgram=0;
	dayFailed=false;
}

const char *const dayFragment=R"(#version 110
uniform vec3 rightRay,upRay,centreRay,sun,horizon,zenith;
uniform vec2 pixel,origin,weather;

float hash(vec2 p)
{
	vec3 q=fract(p.xyx*vec3(0.1031,0.1030,0.0973));
	q+=dot(q,q.yzx+33.33);
	return fract((q.x+q.y)*q.z);
}
float noise2d(vec2 p)
{
	vec2 a=floor(p), b=fract(p);
	b=b*b*(3.0-2.0*b);
	return mix(mix(hash(a),hash(a+vec2(1,0)),b.x),
	           mix(hash(a+vec2(0,1)),hash(a+vec2(1,1)),b.x),b.y);
}
float banks(vec2 p)
{
	mat2 turn=mat2(1.6,1.2,-1.2,1.6);
	float n=0.54*noise2d(p);
	p=turn*p+17.0;
	n+=0.26*noise2d(p);
	p=turn*p+11.0;
	n+=0.13*noise2d(p);
	return n+0.07*noise2d(turn*p);
}
void main()
{
	vec2 ndc=(gl_FragCoord.xy-origin)*pixel-1.0;
	vec3 ray=normalize(centreRay+rightRay*ndc.x+upRay*ndc.y);
	float h=ray.y;
	if(h<=0.0) discard;
	float alt=weather.x, clearAir=weather.y;
	float d=length(ray-sun);
	float glow=1.0/(1.0+22.0*d*d);
	vec3 deep=zenith*vec3(0.70,0.81,0.94);
	vec3 blue=mix(zenith+vec3(0.08,0.13,0.09),deep,smoothstep(0.10,0.95,h));
	vec3 sky=mix(horizon,blue,1.0-exp(-h*(5.0+alt*4.0)));
	sky+=vec3(1.0,0.88,0.67)*(0.48*glow+0.52*exp(-35.0*d));
	sky=mix(sky,vec3(1.0,1.0,0.96),1.0-smoothstep(0.004,0.0065,d));

	// Far cloud banks are scenery, not solid weather. Fade before climbing
	// through their apparent level; the simulator still draws nearby clouds.
	float band=smoothstep(0.035,0.18,h)*(1.0-smoothstep(0.38,0.78,alt));
	if(band>0.0)
	{
		// Curved projection limits radial stretching near the horizon.
		vec2 p=ray.xz*(5.8/(1.0+0.86*h));
		float n=banks(p);
		float mask=smoothstep(0.465,0.645,n);
		// Probe the two broadest scales towards the sun. Denser material
		// in that direction shades the base; exposed rims catch the light.
		vec2 toward=sun.xz-ray.xz*(0.86*sun.y/(1.0+0.86*h));
		vec2 q=p+0.19*toward;
		float cover=0.54*noise2d(q)+0.26*noise2d(mat2(1.6,1.2,-1.2,1.6)*q+17.0)+0.10;
		float shade=smoothstep(0.43,0.73,cover);
		float rim=(1.0-mask)*smoothstep(0.0,0.14,n-cover);
		vec3 cloud=mix(vec3(0.99,0.98,0.95),vec3(0.59,0.68,0.79),shade);
		cloud+=vec3(1.0,0.94,0.83)*(0.22*rim+0.16*glow);
		cloud=mix(horizon,cloud,0.52+0.48*smoothstep(0.03,0.36,h));
		sky=mix(sky,cloud,mask*band*0.96);
	}
	gl_FragColor=vec4(sky,clearAir*smoothstep(0.0,0.038,h));
}
)";

void FsDrawDaySky(const YsColor &horizon,const YsColor &sky,const YsVec3 &sun,double altitude,double visibility)
{
	static const char *setting=std::getenv("YSFLIGHT_DAY_SKY");
	if((setting && 0==std::strcmp(setting,"0")) || dayFailed || visibility<=1200.0 ||
	   dayProjection[0]<=0 || dayProjection[5]<=0) return;
	GLint v[4],previous;
	glGetIntegerv(GL_VIEWPORT,v);
	if(v[2]<=0 || v[3]<=0) return;
	if(!dayProgram)
	{
		dayProgram=FsBuildScreenProgram(dayFragment);
		if(!dayProgram)
		{
			std::fprintf(stderr,"Day sky shader unavailable; retaining original sky.\n");
			dayFailed=true;
			return;
		}
	}
	glGetIntegerv(GL_CURRENT_PROGRAM,&previous);
	glPushAttrib(GL_ENABLE_BIT|GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_CURRENT_BIT);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_ALPHA_TEST);
	glDepthMask(GL_FALSE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
	glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
	glUseProgram(dayProgram);
	auto loc=[](const char *name){return glGetUniformLocation(dayProgram,name);};
	glUniform2f(loc("origin"),(float)v[0],(float)v[1]);
	glUniform2f(loc("pixel"),2.0f/v[2],2.0f/v[3]);
	glUniform2f(loc("weather"),(float)YsBound(altitude/12000.0,0.0,1.0),
	            (float)YsBound((visibility-1200.0)/6800.0,0.0,1.0));
	glUniform3f(loc("horizon"),horizon.Rf(),horizon.Gf(),horizon.Bf());
	glUniform3f(loc("zenith"),sky.Rf(),sky.Gf(),sky.Bf());
	const auto direction=YsUnitVector(sun);
	glUniform3f(loc("sun"),(float)direction.x(),(float)direction.y(),(float)direction.z());

	// Invert the off-axis frustum and transpose the camera rotation.
	GLfloat x[3],y[3],z[3];
	for(int i=0; i<3; ++i)
	{
		x[i]=dayView[4*i]/dayProjection[0];
		y[i]=dayView[4*i+1]/dayProjection[5];
		z[i]=dayProjection[8]*x[i]+dayProjection[9]*y[i]-dayView[4*i+2];
	}
	glUniform3f(loc("rightRay"),x[0],x[1],x[2]);
	glUniform3f(loc("upRay"),y[0],y[1],y[2]);
	glUniform3f(loc("centreRay"),z[0],z[1],z[2]);
	glBegin(GL_TRIANGLES);
	glVertex2f(-1,-1);
	glVertex2f(3,-1);
	glVertex2f(-1,3);
	glEnd();
	glUseProgram(previous);
	glPopAttrib();
}
}

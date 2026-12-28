// Desktop GL 2 compatibility profile. Single pass over the current view.
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace
{
GLuint sceneProgram=0,sceneTexture=0;
int sceneWidth=0,sceneHeight=0;
bool sceneUnavailable=false;

void FsReleaseSceneAA()
{
	if(sceneProgram) glDeleteProgram(sceneProgram);
	if(sceneTexture) glDeleteTextures(1,&sceneTexture);
	sceneProgram=sceneTexture=0;
	sceneWidth=sceneHeight=0;
	sceneUnavailable=false;
}

GLuint FsBuildScreenProgram(const char *fragment)
{
	const char *source[]={
R"(#version 110
void main()
{
	gl_Position=gl_Vertex;
}
)",fragment};
	GLuint program=glCreateProgram();
	if(!program) return 0;
	for(int i=0; i<2; ++i)
	{
		GLuint shader=glCreateShader(i==0 ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
		if(!shader)
		{
			glDeleteProgram(program);
			return 0;
		}
		glShaderSource(shader,1,&source[i],nullptr);
		glCompileShader(shader);
		GLint ok=0;
		glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
		if(ok) glAttachShader(program,shader);
		glDeleteShader(shader);
		if(!ok)
		{
			glDeleteProgram(program);
			return 0;
		}
	}
	glLinkProgram(program);
	GLint linked=0;
	glGetProgramiv(program,GL_LINK_STATUS,&linked);
	if(linked) return program;
	glDeleteProgram(program);
	return 0;
}

GLuint FsBuildSceneAA()
{
	return FsBuildScreenProgram(R"(#version 110
uniform sampler2D frame;
uniform vec2 pixel;
uniform vec2 origin;
float brightness(vec2 uv)
{
	return dot(texture2D(frame,uv).rgb,vec3(0.299,0.587,0.114));
}
void main()
{
	vec2 uv=(gl_FragCoord.xy-origin)*pixel;
	vec4 base=texture2D(frame,uv);
	vec2 x=vec2(pixel.x,0.0), y=vec2(0.0,pixel.y);
	float l=brightness(uv-x), r=brightness(uv+x);
	float d=brightness(uv-y), u=brightness(uv+y);
	float c=dot(base.rgb,vec3(0.299,0.587,0.114));
	float hi=max(c,max(max(l,r),max(u,d)));
	float lo=min(c,min(min(l,r),min(u,d)));
	vec2 slope=vec2(r-l,u-d);
	float strength=max(abs(slope.x),abs(slope.y));
	if(hi-lo<max(0.045,0.12*hi) || strength<0.01)
	{
		gl_FragColor=base;
		return;
	}
	// Sample along the edge; leave horizontal/vertical lines intact.
	vec2 stepUV=vec2(-slope.y,slope.x)*pixel/strength;
	vec3 pair=texture2D(frame,uv+0.75*stepUV).rgb+
	          texture2D(frame,uv-0.75*stepUV).rgb;
	float weight=0.72*clamp(strength/(hi-lo),0.0,1.0);
	gl_FragColor=vec4(mix(base.rgb,0.5*pair,weight),base.a);
}
)");
}

void FsApplySceneAA()
{
	static const bool enabled=[](){
		const char *setting=std::getenv("YSFLIGHT_SCENE_AA");
		return nullptr==setting || 0!=std::strcmp(setting,"0");
	}();
	if(!enabled || sceneUnavailable) return;
	GLint v[4],limit,oldProgram,unit,binding;
	glGetIntegerv(GL_VIEWPORT,v);
	if(v[2]<=0 || v[3]<=0 || v[0]<0 || v[1]<0) return;
	if(!sceneProgram)
	{
		sceneProgram=FsBuildSceneAA();
		if(!sceneProgram)
		{
			std::fprintf(stderr,"Scene AA unavailable: shader setup failed.\n");
			sceneUnavailable=true;
			return;
		}
	}
	glGetIntegerv(GL_ACTIVE_TEXTURE,&unit);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
	if(!sceneTexture)
	{
		glGenTextures(1,&sceneTexture);
		if(!sceneTexture)
		{
			glActiveTexture(unit);
			return;
		}
		glBindTexture(GL_TEXTURE_2D,sceneTexture);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
	}
	glBindTexture(GL_TEXTURE_2D,sceneTexture);
	if(sceneWidth!=v[2] || sceneHeight!=v[3])
	{
		glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
		if(v[2]<=limit && v[3]<=limit)
		{
			glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,v[2],v[3],0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
			glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&sceneWidth);
			glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&sceneHeight);
		}
	}
	if(sceneWidth==v[2] && sceneHeight==v[3])
	{
		glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,v[0],v[1],v[2],v[3]);
		glGetIntegerv(GL_CURRENT_PROGRAM,&oldProgram);
		glPushAttrib(GL_ENABLE_BIT|GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_CURRENT_BIT);
		glDisable(GL_BLEND);
		glDisable(GL_CULL_FACE);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_STENCIL_TEST);
		glDisable(GL_SCISSOR_TEST);
		glDisable(GL_ALPHA_TEST);
		glDepthMask(GL_FALSE);
		glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_FALSE);
		glUseProgram(sceneProgram);
		glUniform1i(glGetUniformLocation(sceneProgram,"frame"),0);
		glUniform2f(glGetUniformLocation(sceneProgram,"pixel"),1.0f/v[2],1.0f/v[3]);
		glUniform2f(glGetUniformLocation(sceneProgram,"origin"),(float)v[0],(float)v[1]);
		glBegin(GL_TRIANGLES);
		glVertex2f(-1,-1);
		glVertex2f( 3,-1);
		glVertex2f(-1, 3);
		glEnd();
		glUseProgram(oldProgram);
		glPopAttrib();
	}
	glBindTexture(GL_TEXTURE_2D,binding);
	glActiveTexture(unit);
}
}

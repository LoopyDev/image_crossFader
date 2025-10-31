#include "ofMain.h"
#include "ofApp.h"

//========================================================================
int main( ){
	ofGLFWWindowSettings s;
	s.setGLVersion(3, 2); // GLSL #version 150
	s.setSize(1280, 720);
	s.title = "Simple Crossfade Utility";
	auto win = ofCreateWindow(s);
	ofRunApp(new ofApp());

}

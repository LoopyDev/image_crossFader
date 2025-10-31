#pragma once
#include "ofMain.h"
#include "ofxDatGui.h"

// ---------------- Settings ----------------
struct AppSettings {
	std::string imageAPath;
	std::string imageBPath;
	int exportWidth = 2048;
	int exportHeight = 858;
	int exportFrames = 49; // inclusive of ends
	std::string exportFolder;
	std::string exportPrefix = "fade_";
	int fitMode = 0; // 0 contain, 1 cover
	int fadeMode = 0; // 0 crossfade, 1 L->R, 2 R->L
	float softnessPct = 10.0f; // 0..50 (% of rect width)

	// Easing
	int easingMode = 1; // 0 = Linear, 1 = Cubic Bezier
	float bezX1 = 0.42f, bezY1 = 0.00f;
	float bezX2 = 0.58f, bezY2 = 1.00f;

	void load(const std::string & file);
	void save(const std::string & file) const;
};

class ofApp : public ofBaseApp {
public:
	// OF lifecycle
	void setup() override;
	void update() override;
	void draw() override;
	void exit() override;
	void keyPressed(int key) override;
	void windowResized(int w, int h) override;

	// GUI handlers
	void onButtonEvent(ofxDatGuiButtonEvent e);
	void onSliderEvent(ofxDatGuiSliderEvent e);
	void onDropdownEvent(ofxDatGuiDropdownEvent e);
	void onTextEvent(ofxDatGuiTextInputEvent e);

private:
	// Constants (UI)
	static constexpr int RHS_W = 360;
	static constexpr int RHS_LABEL_W = 200;

	// Settings / state
	std::string settingsFile = "settings.json";
	AppSettings settings;

	// Canvas / render
	int canvasW = 2048;
	int canvasH = 858;
	ofFbo canvas;

	// Images
	ofImage imgA, imgB;
	bool aLoaded = false, bLoaded = false;

	// Transition
	bool playing = false;
	float progress = 0.0f; // 0..1 linear time progress
	float durationSec = 2.0f;
	double lastTime = 0.0;

	// Prevent recursive slider events
	bool suppressProgressEvent = false;

	// Shader (directional wipe)
	ofShader dirFadeShader;
	bool shaderReady = false;

	// Letterbox preview state
	float lb_dx = 0.0f, lb_dy = 0.0f, lb_scale = 1.0f;

	// GUI
	std::unique_ptr<ofxDatGui> gui;
	ofxDatGuiButton *btnPickA = nullptr, *btnPickB = nullptr, *btnSwap = nullptr;
	ofxDatGuiLabel *lblA = nullptr, *lblB = nullptr;
	ofxDatGuiSlider *sProgress = nullptr, *sDuration = nullptr;
	ofxDatGuiDropdown *ddFadeType = nullptr, *ddFit = nullptr;
	ofxDatGuiSlider *sOutW = nullptr, *sOutH = nullptr, *sFrames = nullptr, *sSoftness = nullptr;
	ofxDatGuiDropdown * ddEasing = nullptr;
	ofxDatGuiSlider *sX1 = nullptr, *sY1 = nullptr, *sX2 = nullptr, *sY2 = nullptr;
	ofxDatGuiTextInput * inputPrefix = nullptr;
	ofxDatGuiButton *btnChooseFolder = nullptr, *btnExport = nullptr, *btnPlayOnce = nullptr;
	ofxDatGuiLabel * lblFolder = nullptr;

	// Helpers
	void allocateCanvas();
	void loadImageA(const std::string & path);
	void loadImageB(const std::string & path);
	void refreshPathLabels();

	ofRectangle fitRect(float srcW, float srcH, float dstW, float dstH, bool cover) const;
	void drawCompositeToFbo(float t);
	void drawPreviewLetterboxed();

	// Export
	bool ensureExportFolder();
	void exportSequence();

	// Playback
	void startPlayOnce();
	void finishPlay();

	// Shader
	void buildDirFadeShader();

	// Easing
	float applyEasing(float u) const;
};

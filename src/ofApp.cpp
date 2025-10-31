#include "ofApp.h"
#include <algorithm>
#include <cmath>

// ---------------- Settings IO ----------------
void AppSettings::load(const std::string & file) {
	try {
		if (ofFile::doesFileExist(ofToDataPath(file, true))) {
			ofJson j = ofLoadJson(file);
			imageAPath = j.value("imageAPath", "");
			imageBPath = j.value("imageBPath", "");
			exportWidth = j.value("exportWidth", 2048);
			exportHeight = j.value("exportHeight", 858);
			exportFrames = j.value("exportFrames", 49);
			exportFolder = j.value("exportFolder", "");
			exportPrefix = j.value("exportPrefix", "fade_");
			fitMode = j.value("fitMode", 0);
			fadeMode = j.value("fadeMode", 0);
			softnessPct = j.value("softnessPct", 10.0f);

			easingMode = j.value("easingMode", 1);
			bezX1 = j.value("bezX1", 0.42f);
			bezY1 = j.value("bezY1", 0.00f);
			bezX2 = j.value("bezX2", 0.58f);
			bezY2 = j.value("bezY2", 1.00f);
		}
	} catch (...) {
		// keep defaults
	}
}
void AppSettings::save(const std::string & file) const {
	ofJson j;
	j["imageAPath"] = imageAPath;
	j["imageBPath"] = imageBPath;
	j["exportWidth"] = exportWidth;
	j["exportHeight"] = exportHeight;
	j["exportFrames"] = exportFrames;
	j["exportFolder"] = exportFolder;
	j["exportPrefix"] = exportPrefix;
	j["fitMode"] = fitMode;
	j["fadeMode"] = fadeMode;
	j["softnessPct"] = softnessPct;

	j["easingMode"] = easingMode;
	j["bezX1"] = bezX1;
	j["bezY1"] = bezY1;
	j["bezX2"] = bezX2;
	j["bezY2"] = bezY2;

	ofSavePrettyJson(file, j);
}

// ---------------- Blending helpers ----------------
static inline void useBlend_keepDstOpaqueAlpha() {
	glEnable(GL_BLEND);
	// RGB:   src*SRC_ALPHA + dst*(1-SRC_ALPHA)
	// Alpha: src*ONE       + dst*(1-SRC_ALPHA)  -> stays 1 when dst alpha is 1
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

static void forceOpaque(ofPixels & pix) {
	if (pix.getNumChannels() == 4) {
		auto * d = pix.getData();
		const size_t n = (size_t)pix.getWidth() * pix.getHeight();
		for (size_t i = 0; i < n; ++i)
			d[i * 4 + 3] = 255;
	}
}

// ---------------- Cubic-bezier easing (robust inversion) ----------------
// Bezier along one axis with endpoints (0, 1) and controls (a, b)
static inline float bezier1D(float a, float b, float t) {
	float omt = 1.0f - t;
	return 3.0f * a * omt * omt * t + 3.0f * b * omt * t * t + t * t * t;
}

static float cubicBezierEaseStable(float u, float x1, float y1, float x2, float y2) {
	// Clamp inputs
	u = ofClamp(u, 0.0f, 1.0f);
	x1 = ofClamp(x1, 0.0f, 1.0f);
	x2 = ofClamp(x2, 0.0f, 1.0f);
	// Ensure monotonic x(t) by enforcing x1 <= x2 (tiny epsilon to avoid equal-controls issue)
	if (x2 < x1) std::swap(x1, x2);
	x2 = std::max(x2, std::min(1.0f, x1 + 1e-5f));

	// Pure bisection to invert x(t) = u (stable, no derivative explosions)
	float lo = 0.0f, hi = 1.0f, t = u;
	for (int i = 0; i < 14; ++i) {
		t = 0.5f * (lo + hi);
		float x = bezier1D(x1, x2, t);
		if (x < u)
			lo = t;
		else
			hi = t;
	}

	float y = bezier1D(ofClamp(y1, 0.0f, 1.0f), ofClamp(y2, 0.0f, 1.0f), t);
	return ofClamp(y, 0.0f, 1.0f);
}

// ---------------- App ----------------
void ofApp::setup() {
	ofEnableArbTex(); // use sampler2DRect (pixel coords)
	ofSetFrameRate(60);
	ofSetWindowTitle("Simple Crossfade Utility");

	settings.load(settingsFile);
	canvasW = std::max(2, settings.exportWidth);
	canvasH = std::max(2, settings.exportHeight);
	allocateCanvas();

	if (!settings.imageAPath.empty()) loadImageA(settings.imageAPath);
	if (!settings.imageBPath.empty()) loadImageB(settings.imageBPath);

	buildDirFadeShader();

	// ---- GUI ----
	gui = std::make_unique<ofxDatGui>(ofxDatGuiAnchor::TOP_RIGHT);
	gui->setWidth(RHS_W, RHS_LABEL_W);
	gui->addLabel("Crossfade · pick images · preview · export");

	btnPickA = gui->addButton("Pick Image A…");
	lblA = gui->addLabel("A: (none)");
	btnPickB = gui->addButton("Pick Image B…");
	lblB = gui->addLabel("B: (none)");
	btnSwap = gui->addButton("Swap A/B");

	gui->addBreak();

	sProgress = gui->addSlider("Progress", 0.0f, 1.0f, progress);
	btnPlayOnce = gui->addButton("Play Fade Once");
	sDuration = gui->addSlider("Duration (s)", 0.25f, 10.0f, durationSec);

	gui->addBreak();
	ddFadeType = gui->addDropdown("Fade Type", { "Crossfade (global)", "Left ? Right", "Right ? Left" });
	ddFadeType->select(std::clamp(settings.fadeMode, 0, 2));
	sSoftness = gui->addSlider("Edge Softness (%)", 0.0f, 50.0f, ofClamp(settings.softnessPct, 0.0f, 50.0f));

	gui->addBreak();
	ddFit = gui->addDropdown("Fit Mode", { "Contain (letterbox)", "Cover (crop)" });
	ddFit->select(std::clamp(settings.fitMode, 0, 1));

	gui->addBreak();
	ddEasing = gui->addDropdown("Easing", { "Linear", "Cubic Bezier" });
	ddEasing->select(std::clamp(settings.easingMode, 0, 1));
	gui->addLabel("Cubic Bezier (x1,y1,x2,y2)");
	sX1 = gui->addSlider("x1", 0.0f, 1.0f, ofClamp(settings.bezX1, 0.0f, 1.0f));
	sY1 = gui->addSlider("y1", 0.0f, 1.0f, ofClamp(settings.bezY1, 0.0f, 1.0f));
	sX2 = gui->addSlider("x2", 0.0f, 1.0f, ofClamp(settings.bezX2, 0.0f, 1.0f));
	sY2 = gui->addSlider("y2", 0.0f, 1.0f, ofClamp(settings.bezY2, 0.0f, 1.0f));

	gui->addBreak();
	sOutW = gui->addSlider("Output Width", 256, 8192, settings.exportWidth);
	sOutH = gui->addSlider("Output Height", 256, 8192, settings.exportHeight);
	sFrames = gui->addSlider("Frames (incl. ends)", 2, 1000, settings.exportFrames);

	gui->addBreak();
	inputPrefix = gui->addTextInput("Filename Prefix", settings.exportPrefix);
	btnChooseFolder = gui->addButton("Choose Output Folder…");
	lblFolder = gui->addLabel(settings.exportFolder.empty() ? "Folder: (not set)" : ("Folder: " + settings.exportFolder));
	btnExport = gui->addButton("Export PNG Sequence");

	gui->onButtonEvent(this, &ofApp::onButtonEvent);
	gui->onSliderEvent(this, &ofApp::onSliderEvent);
	gui->onDropdownEvent(this, &ofApp::onDropdownEvent);
	gui->onTextInputEvent(this, &ofApp::onTextEvent);

	refreshPathLabels();
	lastTime = ofGetElapsedTimef();
}

void ofApp::allocateCanvas() {
	ofFbo::Settings s;
	s.width = canvasW;
	s.height = canvasH;
	s.internalformat = GL_RGBA;
	s.useDepth = false;
	s.useStencil = false;
	s.numSamples = 0;
	canvas.allocate(s);
	canvas.begin();
	ofClear(0, 0, 0, 255);
	canvas.end();
}

void ofApp::update() {
	double now = ofGetElapsedTimef();
	double dt = now - lastTime;
	lastTime = now;

	if (playing && durationSec > 0.0f) {
		progress += (float)(dt / std::max(0.0001, (double)durationSec));
		progress = ofClamp(progress, 0.0f, 1.0f);
		if (progress >= 1.0f) finishPlay();
	}

	// Update UI slider programmatically WITHOUT re-entrancy
	if (sProgress) {
		suppressProgressEvent = true;
		sProgress->setValue(progress);
		suppressProgressEvent = false;
	}

	drawCompositeToFbo(progress);
}

void ofApp::draw() {
	ofClear(0, 0, 0, 255);
	drawPreviewLetterboxed();
	if (gui) gui->draw();
}

void ofApp::exit() {
	settings.save(settingsFile);
}

void ofApp::keyPressed(int key) {
	if (key == ' ') {
		if (!playing) startPlayOnce();
	}
}
void ofApp::windowResized(int, int) { }

// ---------------- GUI events ----------------
void ofApp::onButtonEvent(ofxDatGuiButtonEvent e) {
	if (e.target == btnPickA) {
		auto res = ofSystemLoadDialog("Select Image A");
		if (res.bSuccess) {
			settings.imageAPath = res.getPath();
			loadImageA(settings.imageAPath);
			refreshPathLabels();
			settings.save(settingsFile);
		}
		return;
	}
	if (e.target == btnPickB) {
		auto res = ofSystemLoadDialog("Select Image B");
		if (res.bSuccess) {
			settings.imageBPath = res.getPath();
			loadImageB(settings.imageBPath);
			refreshPathLabels();
			settings.save(settingsFile);
		}
		return;
	}
	if (e.target == btnSwap) {
		std::swap(settings.imageAPath, settings.imageBPath);
		std::swap(imgA, imgB);
		std::swap(aLoaded, bLoaded);
		refreshPathLabels();
		settings.save(settingsFile);
		return;
	}
	if (e.target == btnChooseFolder) {
		auto res = ofSystemLoadDialog("Choose output folder", true);
		if (res.bSuccess) {
			settings.exportFolder = res.getPath();
			if (lblFolder) lblFolder->setLabel("Folder: " + settings.exportFolder);
			settings.save(settingsFile);
		}
		return;
	}
	if (e.target == btnExport) {
		exportSequence();
		return;
	}
	if (e.target == btnPlayOnce) {
		if (!playing) startPlayOnce();
		return;
	}
}

void ofApp::onSliderEvent(ofxDatGuiSliderEvent e) {
	if (e.target == sProgress) {
		// Guard against recursion caused by setValue(progress) in update()
		if (suppressProgressEvent) return;
		if (!playing) {
			progress = ofClamp(e.value, 0.0f, 1.0f);
		}
		// Do NOT call sProgress->setValue(...) here — that causes recursion.
		return;
	}
	if (e.target == sDuration) {
		durationSec = std::max(0.01f, e.value);
		return;
	}
	if (e.target == sOutW) {
		settings.exportWidth = std::max(2, (int)std::round(e.value));
		canvasW = settings.exportWidth;
		settings.save(settingsFile);
		allocateCanvas();
		return;
	}
	if (e.target == sOutH) {
		settings.exportHeight = std::max(2, (int)std::round(e.value));
		canvasH = settings.exportHeight;
		settings.save(settingsFile);
		allocateCanvas();
		return;
	}
	if (e.target == sFrames) {
		settings.exportFrames = std::max(2, (int)std::round(e.value));
		settings.save(settingsFile);
		return;
	}
	if (e.target == sSoftness) {
		settings.softnessPct = ofClamp(e.value, 0.0f, 50.0f);
		settings.save(settingsFile);
		return;
	}
	if (e.target == sX1) {
		settings.bezX1 = ofClamp(e.value, 0.0f, 1.0f);
		settings.save(settingsFile);
		return;
	}
	if (e.target == sY1) {
		settings.bezY1 = ofClamp(e.value, 0.0f, 1.0f);
		settings.save(settingsFile);
		return;
	}
	if (e.target == sX2) {
		settings.bezX2 = ofClamp(e.value, 0.0f, 1.0f);
		settings.save(settingsFile);
		return;
	}
	if (e.target == sY2) {
		settings.bezY2 = ofClamp(e.value, 0.0f, 1.0f);
		settings.save(settingsFile);
		return;
	}
}

void ofApp::onDropdownEvent(ofxDatGuiDropdownEvent e) {
	if (e.target == ddFit) {
		settings.fitMode = e.child; // 0 contain, 1 cover
		settings.save(settingsFile);
		return;
	}
	if (e.target == ddFadeType) {
		settings.fadeMode = e.child; // 0 crossfade, 1 L->R, 2 R->L
		settings.save(settingsFile);
		return;
	}
	if (e.target == ddEasing) {
		settings.easingMode = e.child; // 0 Linear, 1 Cubic
		settings.save(settingsFile);
		return;
	}
}

void ofApp::onTextEvent(ofxDatGuiTextInputEvent e) {
	if (e.target == inputPrefix) {
		settings.exportPrefix = e.text;
		settings.save(settingsFile);
	}
}

// ---------------- Helpers: images & labels ----------------
void ofApp::loadImageA(const std::string & path) {
	aLoaded = false;
	if (path.empty()) return;
	ofFile f(path);
	if (!f.exists()) {
		ofLogWarning() << "Image A not found: " << path;
		return;
	}
	imgA.load(path);
	aLoaded = imgA.isAllocated();
	if (!aLoaded) ofLogWarning() << "Failed to load A: " << path;
}
void ofApp::loadImageB(const std::string & path) {
	bLoaded = false;
	if (path.empty()) return;
	ofFile f(path);
	if (!f.exists()) {
		ofLogWarning() << "Image B not found: " << path;
		return;
	}
	imgB.load(path);
	bLoaded = imgB.isAllocated();
	if (!bLoaded) ofLogWarning() << "Failed to load B: " << path;
}
void ofApp::refreshPathLabels() {
	auto shorten = [](const std::string & p) -> std::string {
		if (p.empty()) return "(none)";
		if (p.size() <= 60) return p;
		return "..." + p.substr(p.size() - 57);
	};
	if (lblA) lblA->setLabel("A: " + shorten(settings.imageAPath));
	if (lblB) lblB->setLabel("B: " + shorten(settings.imageBPath));
	if (lblFolder) lblFolder->setLabel(settings.exportFolder.empty() ? "Folder: (not set)" : ("Folder: " + settings.exportFolder));
}

// ---------------- Helpers: fit & render ----------------
ofRectangle ofApp::fitRect(float srcW, float srcH, float dstW, float dstH, bool cover) const {
	if (srcW < 1 || srcH < 1 || dstW < 1 || dstH < 1) return { 0, 0, 0, 0 };
	float sx = dstW / srcW;
	float sy = dstH / srcH;
	float scale = cover ? std::max(sx, sy) : std::min(sx, sy);
	float w = srcW * scale;
	float h = srcH * scale;
	float x = (dstW - w) * 0.5f;
	float y = (dstH - h) * 0.5f;
	return { x, y, w, h };
}

void ofApp::drawCompositeToFbo(float tLinear) {
	const float t = ofClamp(tLinear, 0.0f, 1.0f);
	const float et = applyEasing(t); // eased progress

	canvas.begin();
	ofClear(0, 0, 0, 255);
	ofEnableAlphaBlending();
	useBlend_keepDstOpaqueAlpha(); // keep FBO alpha opaque

	// A base
	if (aLoaded) {
		auto rA = fitRect(imgA.getWidth(), imgA.getHeight(), canvasW, canvasH, settings.fitMode == 1);
		ofSetColor(255, 255);
		imgA.draw(rA.x, rA.y, rA.width, rA.height);
	}

	// B overlay
	if (bLoaded) {
		auto rB = fitRect(imgB.getWidth(), imgB.getHeight(), canvasW, canvasH, settings.fitMode == 1);

		if (settings.fadeMode == 0 || !shaderReady) {
			// Global crossfade
			ofSetColor(255, (int)ofClamp(et * 255.0f, 0.0f, 255.0f));
			imgB.draw(rB.x, rB.y, rB.width, rB.height);
		} else {
			// Directional with feather
			ofSetColor(255);
			dirFadeShader.begin();
			dirFadeShader.setUniformTexture("tex0", imgB.getTexture(), 0);
			dirFadeShader.setUniform1f("uT", et);
			dirFadeShader.setUniform1f("uSoftness", ofClamp(settings.softnessPct, 0.0f, 50.0f) / 100.0f);
			dirFadeShader.setUniform1i("uMode", settings.fadeMode); // 1=L->R, 2=R->L
			dirFadeShader.setUniform4f("uRect", rB.x, rB.y, rB.width, rB.height);
			imgB.draw(rB.x, rB.y, rB.width, rB.height);
			dirFadeShader.end();
		}
	}

	ofDisableAlphaBlending();
	canvas.end();
}

void ofApp::drawPreviewLetterboxed() {
	const int winW = ofGetWidth();
	const int winH = ofGetHeight();

	int right = RHS_W + 12;
	int top = 10, bottom = 10, left = 10;

	float availW = std::max(2, winW - left - right);
	float availH = std::max(2, winH - top - bottom);

	float sx = availW / (float)canvasW;
	float sy = availH / (float)canvasH;
	float scale = std::min(sx, sy);

	float drawW = canvasW * scale;
	float drawH = canvasH * scale;
	float dx = left + (availW - drawW) * 0.5f;
	float dy = top + (availH - drawH) * 0.5f;

	lb_dx = dx;
	lb_dy = dy;
	lb_scale = scale;

	ofSetColor(255);
	canvas.draw(dx, dy, drawW, drawH); // upright
}

// ---------------- Export ----------------
bool ofApp::ensureExportFolder() {
	if (!settings.exportFolder.empty()) {
		ofDirectory d(settings.exportFolder);
		if (d.exists()) return true;
	}
	auto res = ofSystemLoadDialog("Choose output folder", true);
	if (res.bSuccess) {
		settings.exportFolder = res.getPath();
		if (lblFolder) lblFolder->setLabel("Folder: " + settings.exportFolder);
		settings.save(settingsFile);
		return true;
	}
	ofSystemAlertDialog("Export cancelled: No output folder selected.");
	return false;
}

void ofApp::exportSequence() {
	if (!aLoaded || !bLoaded) {
		ofSystemAlertDialog("Please load both Image A and Image B first.");
		return;
	}
	if (!ensureExportFolder()) return;

	const int W = std::max(2, settings.exportWidth);
	const int H = std::max(2, settings.exportHeight);
	const int N = std::max(2, settings.exportFrames);

	ofFbo fbo;
	ofFbo::Settings s;
	s.width = W;
	s.height = H;
	s.internalformat = GL_RGBA;
	s.useDepth = false;
	s.useStencil = false;
	s.numSamples = 0;
	fbo.allocate(s);

	ofPixels px;
	px.allocate(W, H, OF_PIXELS_RGBA);

	for (int i = 0; i < N; ++i) {
		float t = (N == 1) ? 1.0f : (float)i / (float)(N - 1);
		float et = applyEasing(t);

		fbo.begin();
		ofClear(0, 0, 0, 255);
		ofEnableAlphaBlending();
		useBlend_keepDstOpaqueAlpha(); // keep export alpha solid

		// A
		auto rA = fitRect(imgA.getWidth(), imgA.getHeight(), W, H, settings.fitMode == 1);
		ofSetColor(255, 255);
		imgA.draw(rA.x, rA.y, rA.width, rA.height);

		// B
		auto rB = fitRect(imgB.getWidth(), imgB.getHeight(), W, H, settings.fitMode == 1);
		if (settings.fadeMode == 0 || !shaderReady) {
			ofSetColor(255, (int)ofClamp(et * 255.0f, 0.0f, 255.0f));
			imgB.draw(rB.x, rB.y, rB.width, rB.height);
		} else {
			ofSetColor(255);
			dirFadeShader.begin();
			dirFadeShader.setUniformTexture("tex0", imgB.getTexture(), 0);
			dirFadeShader.setUniform1f("uT", et);
			dirFadeShader.setUniform1f("uSoftness", ofClamp(settings.softnessPct, 0.0f, 50.0f) / 100.0f);
			dirFadeShader.setUniform1i("uMode", settings.fadeMode);
			dirFadeShader.setUniform4f("uRect", rB.x, rB.y, rB.width, rB.height);
			imgB.draw(rB.x, rB.y, rB.width, rB.height);
			dirFadeShader.end();
		}

		ofDisableAlphaBlending();
		fbo.end();

		fbo.readToPixels(px); // upright
		forceOpaque(px); // guarantee opaque PNG
		std::string idx = ofToString(i, 4, '0');
		std::string path = settings.exportFolder + "/" + settings.exportPrefix + idx + ".png";
		ofSaveImage(px, path, OF_IMAGE_QUALITY_BEST);
		ofLogNotice() << "Saved " << path;
	}

	ofSystemAlertDialog("Export complete:\n" + settings.exportFolder);
}

// ---------------- Playback helpers ----------------
void ofApp::startPlayOnce() {
	if (!aLoaded || !bLoaded) {
		ofSystemAlertDialog("Please load both Image A and Image B first.");
		return;
	}
	playing = true;
	progress = 0.0f; // jump to A
	if (sProgress) {
		suppressProgressEvent = true;
		sProgress->setValue(progress);
		suppressProgressEvent = false;
	}
	if (btnPlayOnce) btnPlayOnce->setLabel("Playing…");
}

void ofApp::finishPlay() {
	playing = false;
	progress = 1.0f; // hold on B
	if (sProgress) {
		suppressProgressEvent = true;
		sProgress->setValue(progress);
		suppressProgressEvent = false;
	}
	if (btnPlayOnce) btnPlayOnce->setLabel("Play Fade Once");
}

// ---------------- Shader (directional fades) ----------------
void ofApp::buildDirFadeShader() {
	const std::string vs = R"(
        #version 150
        uniform mat4 modelViewProjectionMatrix;
        in vec4 position;
        in vec2 texcoord;
        out vec2 vTexCoord;
        void main(){
            vTexCoord = texcoord;
            gl_Position = modelViewProjectionMatrix * position;
        }
    )";

	const std::string fs = R"(
        #version 150
        // B texture and its draw rectangle in canvas space
        uniform sampler2DRect tex0;
        uniform vec4  uRect;       // x, y, w, h  (B's draw rect in pixels)
        uniform float uT;          // 0..1
        uniform float uSoftness;   // 0..0.5   (fraction of rect width: full feather width)
        uniform int   uMode;       // 1 = L->R, 2 = R->L

        in vec2 vTexCoord;
        out vec4 outputColor;

        void main(){
            vec4 col = texture(tex0, vTexCoord);

            // Normalized coordinate across B's drawn rect (0..1 left->right)
            float u = (gl_FragCoord.x - uRect.x) / max(1.0, uRect.z);
            u = clamp(u, 0.0, 1.0);

            // Feather half-width in normalized units; keep >= 1px worth
            float halfFeather = clamp(uSoftness * 0.5, 0.0, 0.5);
            halfFeather = max(halfFeather, 1.0 / max(1.0, uRect.z)); // >= 1px normalized

            // Push the feather fully OFF image at t=0 and t=1 by overscanning ±halfFeather
            float eps = 1.0 / max(1.0, uRect.z); // ~1px guard so it’s truly off
            float edge = mix(-halfFeather - eps, 1.0 + halfFeather + eps, clamp(uT, 0.0, 1.0));

            // Direction
            float coord = (uMode == 2) ? (1.0 - u) : u;

            // Soft alpha across the feather band
            float a = smoothstep(edge - halfFeather, edge + halfFeather, coord);

            outputColor = vec4(col.rgb, col.a * a); // RGB from B; alpha as mask
        }
    )";

	shaderReady = dirFadeShader.setupShaderFromSource(GL_VERTEX_SHADER, vs)
		&& dirFadeShader.setupShaderFromSource(GL_FRAGMENT_SHADER, fs);
	if (shaderReady) {
		dirFadeShader.bindDefaults();
		shaderReady = dirFadeShader.linkProgram();
	}
	if (!shaderReady) {
		ofLogError() << "Directional fade shader failed to compile/link. Falling back to global crossfade.";
	}
}

// ---------------- Easing apply ----------------
float ofApp::applyEasing(float u) const {
	if (settings.easingMode == 0) return ofClamp(u, 0.0f, 1.0f); // Linear
	return cubicBezierEaseStable(u, settings.bezX1, settings.bezY1, settings.bezX2, settings.bezY2);
}

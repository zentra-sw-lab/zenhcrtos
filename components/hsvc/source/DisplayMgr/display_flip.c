/* display_flip.c */
//Convert the filp mode by projector mode, dependent on the dts

#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
#endif

typedef struct {
	int init;
	int rotate;
	int hFlip;
	int vFlip;
} RotateParam;

typedef enum HsvcDisplayFilpMode {
	FLIP_MODE_REAR,  //FLIP_MODE_NORMAL,
	FLIP_MODE_CEILING_REAR,  //FLIP_MODE_ROTATE_180, 
	FLIP_MODE_FRONT, //FLIP_MODE_H_MIRROR, 
	FLIP_MODE_CEILING_FRONT, //FLIP_MODE_V_MIRROR, 
}HsvcDisplayFilpMode;

static RotateParam g_dtsRotateRaram[2] = {0, };

#ifdef __linux__
static int GetDtsInt32(const char *path)
{
	int fd = open(path, O_RDONLY);
	int value = -1;
	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4) {
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static int GetDtsString(const char *path, char *string, int size)
{
	int fd = open(path, O_RDONLY);

	if (fd >= 0) {
		read(fd, string, size);
		close(fd);
		return 0;
	}
	return -1;
}
#endif

static void GetRotateByFilpMode(HsvcDisplayFilpMode mode, RotateParam *rotateParam)
{
	int rotate = 0 , hFlip = 0 , vFlip = 0;

	switch (mode) {
	case FLIP_MODE_CEILING_REAR: {
	    //printf("180\n");
	    rotate = ROTATE_TYPE_180;
	    hFlip = 0;
	    vFlip = 0;
	    break;
	} case FLIP_MODE_FRONT: {
		//printf("h_mirror\n");
		rotate = ROTATE_TYPE_0;
		hFlip = 1;
		vFlip = 0;
		break;
	} case FLIP_MODE_CEILING_FRONT:	{
		// printf("v_mirror\n");
		rotate = ROTATE_TYPE_180;
		hFlip = 1;
		vFlip = 0;
		break;
	}
    case FLIP_MODE_REAR: {
		//printf("normal\n");
		rotate = ROTATE_TYPE_0;
		hFlip = 0;
		vFlip = 0;
		break;
	}
	default:
		break;
	}

	rotateParam->rotate = rotate;
	rotateParam->hFlip = hFlip;
	rotateParam->vFlip = vFlip;
}

//get the initialized DTS flip parameters
static int GetDtsFlipParam(RotateParam *initRotate, int disIndex)
{
	if (!initRotate)
		return -1;

	if (g_dtsRotateRaram[disIndex].init) {
		printf("->>> Get inited DE(%d): initRotate = %u hFlip %u vFlip = %u\n", 
			disIndex, g_dtsRotateRaram[disIndex].rotate,
			g_dtsRotateRaram[disIndex].hFlip,
			g_dtsRotateRaram[disIndex].vFlip);

		*initRotate = g_dtsRotateRaram[disIndex];
		return 0;
	}

	int rotate = 0, hFlip = 0, vFlip = 0;
#ifdef __HCRTOS__
	int np;
	if (0 == disIndex)
		np = fdt_node_probe_by_path("/hcrtos/rotate");
	else
		np = fdt_node_probe_by_path("/hcrtos/rotate_4k");

	if (np >= 0) {
		fdt_get_property_u_32_index(np, "rotate", 0, &rotate);
		fdt_get_property_u_32_index(np, "h_flip", 0, &hFlip);
		fdt_get_property_u_32_index(np, "v_flip", 0, &vFlip);
	} else {
		return -1;
	}
#else
	char status[16] = {0};

	if (0 == disIndex) {
		GetDtsString("/proc/device-tree/hcrtos/rotate/status", status, sizeof(status));
		if (!strcmp(status, "okay")) {
			rotate = GetDtsInt32("/proc/device-tree/hcrtos/rotate/rotate");
			hFlip = GetDtsInt32("/proc/device-tree/hcrtos/rotate/h_flip");
			vFlip = GetDtsInt32("/proc/device-tree/hcrtos/rotate/v_flip");
		} else {
			return -1;
		}
	} else {
		GetDtsString("/proc/device-tree/hcrtos/rotate_4k/status", status, sizeof(status));
		if (!strcmp(status, "okay")) {
			rotate = GetDtsInt32("/proc/device-tree/hcrtos_4k/rotate/rotate");
			hFlip = GetDtsInt32("/proc/device-tree/hcrtos_4k/rotate/h_flip");
			vFlip = GetDtsInt32("/proc/device-tree/hcrtos_4k/rotate/v_flip");
		} else {
			return -1;
		}
	}
#endif
	g_dtsRotateRaram[disIndex].rotate = rotate;
	g_dtsRotateRaram[disIndex].hFlip = hFlip;
	g_dtsRotateRaram[disIndex].vFlip = vFlip;
	g_dtsRotateRaram[disIndex].init = 1;

	printf("->>> DE(%d): initRotate = %u hFlip %u vFlip = %u\n", disIndex, rotate,hFlip,vFlip);

	*initRotate = g_dtsRotateRaram[disIndex];
	return 0;
}

//convert the flip param by DTS sttings
void TransferRotateModeByScreen(RotateParam *initRotateParam, 
	RotateParam *outRotateParam, int *fbDevRotate)
{
	int initRotate = initRotateParam->rotate;
	int initHFlip = initRotateParam->hFlip;

	int outRotateMode = outRotateParam->rotate;
	int outHFlip = outRotateParam->hFlip;
	int outVFlip = outRotateParam->vFlip;

	int fbDevRotateMap[4] = { 0,270,180,90 }; //setting is anticlockwise for fvdev
	int rotate = 0 , hFlip = 0 , vFlip = 0;

	rotate = outRotateMode;

	//if screen is V screen,hFlip and vFlip exchange
	if (initRotate == 0 || initRotate == 180) {
		hFlip = outHFlip;
		vFlip = outVFlip;
	} else {
		hFlip = outVFlip;
		vFlip = outHFlip;
	}

	/*setting in dts is anticlockwise */
	/*calc rotate mode*/
	if (initRotate == 270) {
		rotate = (rotate + 1) & 3;
	} else if (initRotate == 90) {
		rotate = (rotate + 3) & 3;
	}
	else if (initRotate == 180) {
		rotate = (rotate + 2) & 3;
	}

	/*transfer vFlip to hFlip with rotate
	*rotate 0 + H
	*rotate 0 + V--> rotate 180 +H
	*rotate 180 + H
	*rotate 180 + V --> rotate 0  + H 
	*rotate 90 + H
	*rotate 90 + V--> rotate 270 +H
	*rotate 270 +H
	*rotate 270 +V--> rotate 90 + H 
	*/
	if (vFlip == 1) {
		switch (rotate) {
		case ROTATE_TYPE_0:
			rotate = ROTATE_TYPE_180;
			break;
		case ROTATE_TYPE_90:
			rotate = ROTATE_TYPE_270;
			break;
		case ROTATE_TYPE_180:
			rotate = ROTATE_TYPE_0;
			break;
		case ROTATE_TYPE_270:
			rotate = ROTATE_TYPE_90;
			break;
		default:
			break;
		}
		vFlip = 0;
		hFlip = 1;
	}

	hFlip = hFlip ^ initHFlip;
	outRotateParam->rotate = rotate;
	outRotateParam->hFlip = hFlip;
	outRotateParam->vFlip = 0;

	if (fbDevRotate !=  NULL) {
		*fbDevRotate = fbDevRotateMap[rotate];
	}

}

//input the flipParam->flipMode, convert output 
//the flipParam->mirrorMode and rotateMode
static int ConvertSystemFlipMode(HsvcDisplayMgrFlipParam *flipParam, int disIndex)
{
	int fbDevRotate;
	int hFlip;
	int vFlip;
	RotateParam initRotate = {0, };
	RotateParam outRotate = {0, };
	HsvcDisplayFilpMode flipMode = (HsvcDisplayFilpMode)flipParam->flipMode;

	GetDtsFlipParam(&initRotate, disIndex);
	GetRotateByFilpMode(flipMode, &outRotate);
	TransferRotateModeByScreen(&initRotate, &outRotate, &fbDevRotate);

	flipParam->fbRotate = fbDevRotate;
	flipParam->disRotateMode = outRotate.rotate;
	flipParam->horizontalMirror = outRotate.hFlip;
	flipParam->verticalMirror = outRotate.vFlip;
	return 0;
}

/**
 * Transform 4-point keystone coordinates based on display rotation and mirror parameters
 *
 * This is the core transformation function that handles all rotation angles and mirror modes.
 * Transformation order: User coords -> [Rotation] -> [H-Mirror] -> Driver coords
 *
 * Rotation transformation (counter-clockwise, origin at top-left):
 *   rotate=0 (0°):   Point mapping A→x0 B→x1 C→x2 D→x3, Formula: (x,y)
 *   rotate=1 (90°):  Point mapping A→x3 B→x0 C→x1 D→x2, Formula: (y, W-x)
 *   rotate=2 (180°): Point mapping A→x2 B→x3 C→x0 D→x1, Formula: (W-x, H-y)
 *   rotate=3 (270°): Point mapping A→x1 B→x2 C→x3 D→x0, Formula: (H-y, x)
 *
 * Horizontal mirror (applied after rotation):
 *   hMirror=0: No change
 *   hMirror=1: Left-right flip, mirror width = (rotate=90/270) ? H : W
 *
 * Note: This function supports LCD screens with any default orientation (normal/inverted/vertical).
 * The rotateType and hMirror parameters should come from flipParam.disRotateMode and 
 * flipParam.horizontalMirror, which already include DTS configuration and projection mode.
 *
 * @param rotateType: Rotation type: 0=0°, 1=90°, 2=180°, 3=270° (counter-clockwise)
 * @param hMirror: Horizontal mirror flag: 0=no mirror, 1=mirror
 * @param inputPoints: Input 4-point coordinates [4][2] in user/physical coordinate system (ABCD)
 * @param outputPoints: Output transformed coordinates [4][2] for driver (x0y0~x3y3)
 * @param screenWidth: Physical screen width W
 * @param screenHeight: Physical screen height H
 */
static void TransformKeystone4pByDisplayParams(
	int rotateType,
	int hMirror,
	float inputPoints[4][2],
	float outputPoints[4][2],
	uint16_t screenWidth,
	uint16_t screenHeight)
{
	float tempPoints[4][2];
	
	// Step 1: Apply rotation transformation
	switch (rotateType) {
	case 0: {  // ROTATE_TYPE_0 (0°)
		// Point mapping: A→(x0,y0), B→(x1,y1), C→(x2,y2), D→(x3,y3)
		// Coordinate transform: (x, y) → (x, y)
		for (int i = 0; i < 4; i++) {
			tempPoints[i][0] = inputPoints[i][0];
			tempPoints[i][1] = inputPoints[i][1];
		}
		break;
	}
	
	case 1: {  // ROTATE_TYPE_90 (90° counter-clockwise). The rotate of DTS is 270°
		// Point mapping: A→(x3,y3), B→(x0,y0), C→(x1,y1), D→(x2,y2)
		// Coordinate transform: (x, y) → (y, W-x)
		// Output range: [0,H] x [0,W] (width and height swapped)
		
#if 0
		// (x0,y0) <- B: from inputPoints[1]
		tempPoints[0][0] = inputPoints[1][1];  // y
		tempPoints[0][1] = screenWidth - inputPoints[1][0];  // W-x
		
		// (x1,y1) <- C: from inputPoints[2]
		tempPoints[1][0] = inputPoints[2][1];
		tempPoints[1][1] = screenWidth - inputPoints[2][0];
		
		// (x2,y2) <- D: from inputPoints[3]
		tempPoints[2][0] = inputPoints[3][1];
		tempPoints[2][1] = screenWidth - inputPoints[3][0];
		
		// (x3,y3) <- A: from inputPoints[0]
		tempPoints[3][0] = inputPoints[0][1];
		tempPoints[3][1] = screenWidth - inputPoints[0][0];
#else
		// (x0,y0) <- B: from inputPoints[1]
		tempPoints[0][0] = (screenHeight - inputPoints[1][1]) * screenWidth / screenHeight;  // W-x
		tempPoints[0][1] = inputPoints[1][0] * screenHeight / screenWidth;  // y
		
		// (x1,y1) <- C: from inputPoints[2]
		tempPoints[1][0] = (screenHeight - inputPoints[2][1]) * screenWidth / screenHeight ;
		tempPoints[1][1] = inputPoints[2][0] * screenHeight / screenWidth;
		
		// (x2,y2) <- D: from inputPoints[3]
		tempPoints[2][0] = (screenHeight - inputPoints[3][1]) * screenWidth / screenHeight;
		tempPoints[2][1] = inputPoints[3][0] * screenHeight / screenWidth;  // y;
		
		// (x3,y3) <- A: from inputPoints[0]
		tempPoints[3][0] = (screenHeight - inputPoints[0][1]) * screenWidth / screenHeight;
		tempPoints[3][1] = inputPoints[0][0] * screenHeight / screenWidth;
#endif		
		break;
	}
	
	case 2: {  // ROTATE_TYPE_180 (180°)
		// Point mapping: A→(x2,y2), B→(x3,y3), C→(x0,y0), D→(x1,y1)
		// Coordinate transform: (x, y) → (W-x, H-y)
		
		// (x0,y0) <- C: from inputPoints[2]
		tempPoints[0][0] = screenWidth - inputPoints[2][0];
		tempPoints[0][1] = screenHeight - inputPoints[2][1];
		
		// (x1,y1) <- D: from inputPoints[3]
		tempPoints[1][0] = screenWidth - inputPoints[3][0];
		tempPoints[1][1] = screenHeight - inputPoints[3][1];
		
		// (x2,y2) <- A: from inputPoints[0]
		tempPoints[2][0] = screenWidth - inputPoints[0][0];
		tempPoints[2][1] = screenHeight - inputPoints[0][1];
		
		// (x3,y3) <- B: from inputPoints[1]
		tempPoints[3][0] = screenWidth - inputPoints[1][0];
		tempPoints[3][1] = screenHeight - inputPoints[1][1];
		break;
	}
	
	case 3: {  // ROTATE_TYPE_270 (270° counter-clockwise = 90° clockwise). The rotate of DTS is 90°
		// Point mapping: A→(x1,y1), B→(x2,y2), C→(x3,y3), D→(x0,y0)
		// Coordinate transform: (x, y) → (H-y, x)
		// Output range: [0,H] x [0,W] (width and height swapped)
	#if 0
	    // (x0,y0) <- D: from inputPoints[3]
	    tempPoints[0][0] = screenHeight - inputPoints[3][1];  // H-y
	    tempPoints[0][1] = inputPoints[3][0];  // x
	    
	    // (x1,y1) <- A: from inputPoints[0]
	    tempPoints[1][0] = screenHeight - inputPoints[0][1];
	    tempPoints[1][1] = inputPoints[0][0];
	    
	    // (x2,y2) <- B: from inputPoints[1]
	    tempPoints[2][0] = screenHeight - inputPoints[1][1];
	    tempPoints[2][1] = inputPoints[1][0];
	    
	    // (x3,y3) <- C: from inputPoints[2]
	    tempPoints[3][0] = screenHeight - inputPoints[2][1];
	    tempPoints[3][1] = inputPoints[2][0];
	#else
	    // (x0,y0) <- D: from inputPoints[3]
	    tempPoints[0][0] = inputPoints[3][1] * screenWidth / screenHeight;  // y scaled
	    tempPoints[0][1] = (screenWidth - inputPoints[3][0]) * screenHeight / screenWidth;  // W-x scaled
	    
	    // (x1,y1) <- A: from inputPoints[0]
	    tempPoints[1][0] = inputPoints[0][1] * screenWidth / screenHeight;
	    tempPoints[1][1] = (screenWidth - inputPoints[0][0]) * screenHeight / screenWidth;
	    
	    // (x2,y2) <- B: from inputPoints[1]
	    tempPoints[2][0] = inputPoints[1][1] * screenWidth / screenHeight;
	    tempPoints[2][1] = (screenWidth - inputPoints[1][0]) * screenHeight / screenWidth;
	    
	    // (x3,y3) <- C: from inputPoints[2]
	    tempPoints[3][0] = inputPoints[2][1] * screenWidth / screenHeight;
	    tempPoints[3][1] = (screenWidth - inputPoints[2][0]) * screenHeight / screenWidth;
	#endif
		break;
	}
	
	default:
		// Unknown rotation type, use identity transform
		for (int i = 0; i < 4; i++) {
			tempPoints[i][0] = inputPoints[i][0];
			tempPoints[i][1] = inputPoints[i][1];
		}
		break;
	}
	
	/*
	printf("[Keystone4p] mid temp: (x0,y0)(%.0f,%.0f) (x1,y1)(%.0f,%.0f) (x2,y2)(%.0f,%.0f) (x3,y3)(%.0f,%.0f)\n",
		tempPoints[0][0], tempPoints[0][1],
		tempPoints[1][0], tempPoints[1][1],
		tempPoints[2][0], tempPoints[2][1],
		tempPoints[3][0], tempPoints[3][1]);
	*/

	// Step 2: Apply horizontal mirror (after rotation)
	if (hMirror) {
#if 0
		if (rotateType == 0 || rotateType == 2) {
			// Mirror width depends on rotation
			// For 0°/180°: mirror width = screenWidth
			// For 90°/270°: mirror width = screenHeight (because coordinate system is rotated)
			uint16_t mirrorWidth = (rotateType == 1 || rotateType == 3) ? 
				screenHeight : screenWidth;
			
			// Apply horizontal mirror and swap left-right points
			for (int i = 0; i < 4; i++) {
				outputPoints[i][0] = mirrorWidth - tempPoints[i][0];
				outputPoints[i][1] = tempPoints[i][1];
			}
			
			// Swap point positions (left <-> right)
			// After mirror: x0<->x3, x1<->x2
			float tmp0[2], tmp1[2];
			tmp0[0] = outputPoints[0][0]; tmp0[1] = outputPoints[0][1];
			tmp1[0] = outputPoints[1][0]; tmp1[1] = outputPoints[1][1];
			
			outputPoints[0][0] = outputPoints[3][0]; outputPoints[0][1] = outputPoints[3][1];
			outputPoints[1][0] = outputPoints[2][0]; outputPoints[1][1] = outputPoints[2][1];
			outputPoints[2][0] = tmp1[0]; outputPoints[2][1] = tmp1[1];
			outputPoints[3][0] = tmp0[0]; outputPoints[3][1] = tmp0[1];
		} 
		else
#endif			
		{	
			// Swap point positions (left <-> right)
			// After mirror: x0<->x3, x1<->x2
			
			outputPoints[0][0] = screenWidth - tempPoints[3][0];
			outputPoints[0][1] = tempPoints[3][1];
			outputPoints[1][0] = screenWidth - tempPoints[2][0];
			outputPoints[1][1] = tempPoints[2][1];
			outputPoints[2][0] = screenWidth - tempPoints[1][0];
			outputPoints[2][1] = tempPoints[1][1];
			outputPoints[3][0] = screenWidth - tempPoints[0][0];
			outputPoints[3][1] = tempPoints[0][1];

		}

	} else {
		// No mirror, copy temp to output
		for (int i = 0; i < 4; i++) {
			outputPoints[i][0] = tempPoints[i][0];
			outputPoints[i][1] = tempPoints[i][1];
		}
	}
}

/**
 * Legacy wrapper function for backward compatibility
 * 
 * This function maintains the old flipMode-based interface for existing code.
 * It internally converts flipMode enumeration to rotateType + hMirror parameters
 * and calls the new generic transformation function.
 * 
 * FlipMode to Parameter mapping:
 *   FLIP_MODE_REAR          -> rotate=0°,  hMirror=0 (No transform)
 *   FLIP_MODE_CEILING_REAR  -> rotate=180°, hMirror=0 (Rotate 180)
 *   FLIP_MODE_FRONT         -> rotate=0°,  hMirror=1 (H-Mirror)
 *   FLIP_MODE_CEILING_FRONT -> rotate=180°, hMirror=1 (Rotate 180 + H-Mirror)
 * 
 * @param flipMode: Projection flip mode enumeration (legacy interface)
 * @param inputPoints: Input 4-point coordinates [4][2] (ABCD)
 * @param outputPoints: Output transformed coordinates [4][2] (x0y0~x3y3)
 * @param screenWidth: Physical screen width
 * @param screenHeight: Physical screen height
 */
static void TransformKeystone4pByFlipMode(
	HsvcDisplayFilpMode flipMode,
	float inputPoints[4][2],
	float outputPoints[4][2],
	uint16_t screenWidth,
	uint16_t screenHeight)
{
	int rotateType = 0;
	int hMirror = 0;
	
	switch (flipMode) {
	case FLIP_MODE_REAR:
		rotateType = 0; hMirror = 0; break;
	case FLIP_MODE_CEILING_REAR:
		rotateType = 2; hMirror = 0; break;
	case FLIP_MODE_FRONT:
		rotateType = 0; hMirror = 1; break;
	case FLIP_MODE_CEILING_FRONT:
		rotateType = 2; hMirror = 1; break;
	default:
		rotateType = 0; hMirror = 0; break;
	}
	
	TransformKeystone4pByDisplayParams(
		rotateType, hMirror,
		inputPoints, outputPoints,
		screenWidth, screenHeight);
}

/**
 * Transform keystone angle parameters based on display rotation and mirror parameters
 *
 * This is the core angle transformation function that handles all rotation angles and mirror modes.
 * Transformation order: Input angles -> [Rotation] -> [H-Mirror] -> Output angles
 *
 * Rotation transforms (counter-clockwise):
 *   rotate=0 (0°):   (yaw, pitch, roll) → (yaw, pitch, roll)
 *   rotate=1 (90°):  (yaw, pitch, roll) → (-pitch, yaw, roll)
 *   rotate=2 (180°): (yaw, pitch, roll) → (-yaw, -pitch, roll)
 *   rotate=3 (270°): (yaw, pitch, roll) → (pitch, -yaw, roll)
 *
 * Horizontal mirror transform (applied after rotation):
 *   hMirror=0: No change
 *   hMirror=1: (yaw, pitch, roll) → (-yaw, pitch, -roll)
 *
 * Physical meaning:
 *   - Yaw: Rotation around vertical axis (left/right tilt)
 *   - Pitch: Rotation around horizontal axis (up/down tilt)
 *   - Roll: Rotation around depth axis (screen rotation)
 *
 * Note: The rotateType and hMirror parameters should come from flipParam.disRotateMode
 * and flipParam.horizontalMirror, which already include DTS configuration.
 *
 * @param rotateType: Rotation type: 0=0°, 1=90°, 2=180°, 3=270° (counter-clockwise)
 * @param hMirror: Horizontal mirror flag: 0=no mirror, 1=mirror
 * @param inputYaw: Input yaw angle (left/right tilt)
 * @param inputPitch: Input pitch angle (up/down tilt)
 * @param inputRoll: Input roll angle (screen rotation)
 * @param outputYaw: Output transformed yaw angle
 * @param outputPitch: Output transformed pitch angle
 * @param outputRoll: Output transformed roll angle
 */
static void TransformKeystoneAngleByDisplayParams(
	int rotateType,
	int hMirror,
	float inputYaw,
	float inputPitch,
	float inputRoll,
	float *outputYaw,
	float *outputPitch,
	float *outputRoll)
{
	float tempYaw, tempPitch, tempRoll;
	
	// Step 1: Apply rotation transformation
	switch (rotateType) {
	case 0:  // ROTATE_TYPE_0 (0°)
		tempYaw = inputYaw;
		tempPitch = inputPitch;
		tempRoll = inputRoll;
		break;
	
	case 1:  // ROTATE_TYPE_90 (90° counter-clockwise)
		// Coordinate system rotates: X→Y, Y→-X
		// Yaw (around Z/vertical axis) affects what was horizontal, now vertical
		// Pitch (around X/horizontal axis) affects what was vertical, now horizontal
		tempYaw = -inputPitch;
		tempPitch = inputYaw;
		tempRoll = inputRoll;
		break;
	
	case 2:  // ROTATE_TYPE_180 (180°)
		// Left becomes right, up becomes down
		tempYaw = -inputYaw;
		tempPitch = -inputPitch;
		tempRoll = inputRoll;
		break;
	
	case 3:  // ROTATE_TYPE_270 (270° counter-clockwise = 90° clockwise)
		// Coordinate system rotates: X→-Y, Y→X
		tempYaw = inputPitch;
		tempPitch = -inputYaw;
		tempRoll = inputRoll;
		break;
	
	default:
		tempYaw = inputYaw;
		tempPitch = inputPitch;
		tempRoll = inputRoll;
		break;
	}
	
	// Step 2: Apply horizontal mirror (after rotation)
	if (hMirror) {
		// Left-right flip
		*outputYaw = -tempYaw;
		*outputPitch = tempPitch;
		*outputRoll = -tempRoll;
	} else {
		*outputYaw = tempYaw;
		*outputPitch = tempPitch;
		*outputRoll = tempRoll;
	}
}

/**
 * Legacy wrapper function for backward compatibility
 *
 * This function maintains the old flipMode-based interface for existing code.
 * It internally converts flipMode enumeration to rotateType + hMirror parameters
 * and calls the new generic transformation function.
 *
 * FlipMode to Parameter mapping:
 *   FLIP_MODE_REAR          -> rotate=0°,  hMirror=0 (No transform)
 *   FLIP_MODE_CEILING_REAR  -> rotate=180°, hMirror=0 (Rotate 180)
 *   FLIP_MODE_FRONT         -> rotate=0°,  hMirror=1 (H-Mirror)
 *   FLIP_MODE_CEILING_FRONT -> rotate=180°, hMirror=1 (Rotate 180 + H-Mirror)
 *
 * @param flipMode: Projection flip mode enumeration (legacy interface)
 * @param inputYaw: Input yaw angle (left/right tilt)
 * @param inputPitch: Input pitch angle (up/down tilt)
 * @param inputRoll: Input roll angle (screen rotation)
 * @param outputYaw: Output transformed yaw angle
 * @param outputPitch: Output transformed pitch angle
 * @param outputRoll: Output transformed roll angle
 */
static void TransformKeystoneAngleByFlipMode(
	HsvcDisplayFilpMode flipMode,
	float inputYaw,
	float inputPitch,
	float inputRoll,
	float *outputYaw,
	float *outputPitch,
	float *outputRoll)
{
	int rotateType = 0;
	int hMirror = 0;
	
	switch (flipMode) {
	case FLIP_MODE_REAR:
		rotateType = 0; hMirror = 0; break;
	case FLIP_MODE_CEILING_REAR:
		rotateType = 2; hMirror = 0; break;
	case FLIP_MODE_FRONT:
		rotateType = 0; hMirror = 1; break;
	case FLIP_MODE_CEILING_FRONT:
		rotateType = 2; hMirror = 1; break;
	default:
		rotateType = 0; hMirror = 0; break;
	}
	
	TransformKeystoneAngleByDisplayParams(
		rotateType, hMirror,
		inputYaw, inputPitch, inputRoll,
		outputYaw, outputPitch, outputRoll);
}

/**
 * Inverse transform 4-point keystone coordinates back to user perspective
 *
 * This is the inverse operation of TransformKeystone4pByDisplayParams.
 * Transformation order: Driver coords -> [Inverse H-Mirror] -> [Inverse Rotation] -> User coords
 *
 * The inverse operations are applied in reverse order:
 *   1. First undo horizontal mirror (if applied)
 *   2. Then undo rotation transformation
 *
 * Inverse rotation formulas:
 *   rotate=0 (0°):   Inverse: (x',y') → (x',y')
 *   rotate=1 (90°):  Inverse: (x',y') → (W-y', x')
 *   rotate=2 (180°): Inverse: (x',y') → (W-x', H-y')
 *   rotate=3 (270°): Inverse: (x',y') → (y', H-x')
 *
 * Use case: When reading coordinates from driver (which are in transformed format),
 * convert them back to user's physical screen coordinate system for storage.
 *
 * @param rotateType: Rotation type: 0=0°, 1=90°, 2=180°, 3=270° (counter-clockwise)
 * @param hMirror: Horizontal mirror flag: 0=no mirror, 1=mirror
 * @param transformedPoints: Input transformed coordinates [4][2] (from driver)
 * @param originalPoints: Output original coordinates [4][2] (user perspective in physical coords)
 * @param screenWidth: Physical screen width W
 * @param screenHeight: Physical screen height H
 */
static void InverseTransformKeystone4pByDisplayParams(
	int rotateType,
	int hMirror,
	float transformedPoints[4][2],
	float originalPoints[4][2],
	uint16_t screenWidth,
	uint16_t screenHeight)
{
	float tempPoints[4][2];
	
	// Step 1: Inverse horizontal mirror (if applied)
	if (hMirror) {
		// Forward transform always keeps driver-space X range normalized to screenWidth,
		// even for rotate=90/270, so inverse mirror must use the same width baseline.
		uint16_t mirrorWidth = screenWidth;
		
		// First swap point positions back (inverse of left-right swap)
		float swappedPoints[4][2];
		swappedPoints[0][0] = transformedPoints[3][0]; swappedPoints[0][1] = transformedPoints[3][1];
		swappedPoints[1][0] = transformedPoints[2][0]; swappedPoints[1][1] = transformedPoints[2][1];
		swappedPoints[2][0] = transformedPoints[1][0]; swappedPoints[2][1] = transformedPoints[1][1];
		swappedPoints[3][0] = transformedPoints[0][0]; swappedPoints[3][1] = transformedPoints[0][1];
		
		// Then apply inverse mirror
		for (int i = 0; i < 4; i++) {
			tempPoints[i][0] = mirrorWidth - swappedPoints[i][0];
			tempPoints[i][1] = swappedPoints[i][1];
		}
	} else {
		// No mirror, copy input to temp
		for (int i = 0; i < 4; i++) {
			tempPoints[i][0] = transformedPoints[i][0];
			tempPoints[i][1] = transformedPoints[i][1];
		}
	}
	
	// Step 2: Inverse rotation transformation
	switch (rotateType) {
	case 0: {  // ROTATE_TYPE_0 (0°)
		// Identity: just copy
		for (int i = 0; i < 4; i++) {
			originalPoints[i][0] = tempPoints[i][0];
			originalPoints[i][1] = tempPoints[i][1];
		}
		break;
	}
	
	case 1: {  // Inverse of 90° CCW = 270° CCW. rotate of DTS is 270°
		// Forward: (x, y) → ((screenHeight - y) * screenWidth / screenHeight, x * screenHeight / screenWidth)
		// Inverse: (x', y') → (y' * screenWidth / screenHeight, screenHeight - (x' * screenHeight / screenWidth))
		// Point mapping: (x0,y0)→B, (x1,y1)→C, (x2,y2)→D, (x3,y3)→A

#if 0
		// A <- (x3,y3): from tempPoints[3]
		originalPoints[0][0] = screenWidth - tempPoints[3][1];  // W-y'
		originalPoints[0][1] = tempPoints[3][0];  // x'
		
		// B <- (x0,y0): from tempPoints[0]
		originalPoints[1][0] = screenWidth - tempPoints[0][1];
		originalPoints[1][1] = tempPoints[0][0];
		
		// C <- (x1,y1): from tempPoints[1]
		originalPoints[2][0] = screenWidth - tempPoints[1][1];
		originalPoints[2][1] = tempPoints[1][0];
		
		// D <- (x2,y2): from tempPoints[2]
		originalPoints[3][0] = screenWidth - tempPoints[2][1];
		originalPoints[3][1] = tempPoints[2][0];
#else
		// A <- (x3,y3): from tempPoints[3]
		originalPoints[0][0] = tempPoints[3][1] * screenWidth / screenHeight;  // y' * W/H
		originalPoints[0][1] = screenHeight - (tempPoints[3][0] * screenHeight / screenWidth);  // H - (x' * H/W)
		
		// B <- (x0,y0): from tempPoints[0]
		originalPoints[1][0] = tempPoints[0][1] * screenWidth / screenHeight;
		originalPoints[1][1] = screenHeight - (tempPoints[0][0] * screenHeight / screenWidth);
		
		// C <- (x1,y1): from tempPoints[1]
		originalPoints[2][0] = tempPoints[1][1] * screenWidth / screenHeight;
		originalPoints[2][1] = screenHeight - (tempPoints[1][0] * screenHeight / screenWidth);
		
		// D <- (x2,y2): from tempPoints[2]
		originalPoints[3][0] = tempPoints[2][1] * screenWidth / screenHeight;
		originalPoints[3][1] = screenHeight - (tempPoints[2][0] * screenHeight / screenWidth);
#endif
		break;
	}
	
	case 2: {  // Inverse of 180° = 180°
		// Forward: (x, y) → (W-x, H-y)
		// Inverse: (x', y') → (W-x', H-y') (self-inverse)
		// Point mapping: (x0,y0)→C, (x1,y1)→D, (x2,y2)→A, (x3,y3)→B
		
		// A <- (x2,y2): from tempPoints[2]
		originalPoints[0][0] = screenWidth - tempPoints[2][0];
		originalPoints[0][1] = screenHeight - tempPoints[2][1];
		
		// B <- (x3,y3): from tempPoints[3]
		originalPoints[1][0] = screenWidth - tempPoints[3][0];
		originalPoints[1][1] = screenHeight - tempPoints[3][1];
		
		// C <- (x0,y0): from tempPoints[0]
		originalPoints[2][0] = screenWidth - tempPoints[0][0];
		originalPoints[2][1] = screenHeight - tempPoints[0][1];
		
		// D <- (x1,y1): from tempPoints[1]
		originalPoints[3][0] = screenWidth - tempPoints[1][0];
		originalPoints[3][1] = screenHeight - tempPoints[1][1];
		break;
	}
	
	case 3: {  // Inverse of 270° CCW = 90° CCW, the rotate of DTS is 90°
		// Forward: (x, y) → (y * screenWidth / screenHeight, (screenWidth - x) * screenHeight / screenWidth)
		// Inverse: (x', y') → (screenWidth - (y' * screenWidth / screenHeight), x' * screenHeight / screenWidth)
		// Point mapping: (x0,y0)→D, (x1,y1)→A, (x2,y2)→B, (x3,y3)→C

#if 0
		// A <- (x1,y1): from tempPoints[1]
		originalPoints[0][0] = tempPoints[1][1];  // y'
		originalPoints[0][1] = screenHeight - tempPoints[1][0];  // H-x'
		
		// B <- (x2,y2): from tempPoints[2]
		originalPoints[1][0] = tempPoints[2][1];
		originalPoints[1][1] = screenHeight - tempPoints[2][0];
		
		// C <- (x3,y3): from tempPoints[3]
		originalPoints[2][0] = tempPoints[3][1];
		originalPoints[2][1] = screenHeight - tempPoints[3][0];
		
		// D <- (x0,y0): from tempPoints[0]
		originalPoints[3][0] = tempPoints[0][1];
		originalPoints[3][1] = screenHeight - tempPoints[0][0];
#else
		// A <- (x1,y1): from tempPoints[1]
		originalPoints[0][0] = screenWidth - (tempPoints[1][1] * screenWidth / screenHeight);  // W - (y' * W/H)
		originalPoints[0][1] = tempPoints[1][0] * screenHeight / screenWidth;  // x' * H/W
		
		// B <- (x2,y2): from tempPoints[2]
		originalPoints[1][0] = screenWidth - (tempPoints[2][1] * screenWidth / screenHeight);
		originalPoints[1][1] = tempPoints[2][0] * screenHeight / screenWidth;
		
		// C <- (x3,y3): from tempPoints[3]
		originalPoints[2][0] = screenWidth - (tempPoints[3][1] * screenWidth / screenHeight);
		originalPoints[2][1] = tempPoints[3][0] * screenHeight / screenWidth;
		
		// D <- (x0,y0): from tempPoints[0]
		originalPoints[3][0] = screenWidth - (tempPoints[0][1] * screenWidth / screenHeight);
		originalPoints[3][1] = tempPoints[0][0] * screenHeight / screenWidth;
#endif
		break;
	}
	
	default:
		for (int i = 0; i < 4; i++) {
			originalPoints[i][0] = tempPoints[i][0];
			originalPoints[i][1] = tempPoints[i][1];
		}
		break;
	}
}

/**
 * Legacy wrapper function for backward compatibility
 *
 * This function maintains the old flipMode-based interface for existing code.
 * It internally converts flipMode enumeration to rotateType + hMirror parameters
 * and calls the new generic inverse transformation function.
 *
 * Use case: Convert driver coordinates back to user's perspective when reading
 * from driver (e.g., after angle mode or auto mode calculates 4-point coordinates).
 *
 * FlipMode to Parameter mapping:
 *   FLIP_MODE_REAR          -> rotate=0°,  hMirror=0
 *   FLIP_MODE_CEILING_REAR  -> rotate=180°, hMirror=0
 *   FLIP_MODE_FRONT         -> rotate=0°,  hMirror=1
 *   FLIP_MODE_CEILING_FRONT -> rotate=180°, hMirror=1
 *
 * @param flipMode: Projection flip mode enumeration (legacy interface)
 * @param transformedPoints: Input transformed coordinates [4][2] (from driver)
 * @param originalPoints: Output original coordinates [4][2] (user perspective)
 * @param screenWidth: Physical screen width
 * @param screenHeight: Physical screen height
 */
static void InverseTransformKeystone4pByFlipMode(
	HsvcDisplayFilpMode flipMode,
	float transformedPoints[4][2],
	float originalPoints[4][2],
	uint16_t screenWidth,
	uint16_t screenHeight)
{
	int rotateType = 0;
	int hMirror = 0;
	
	switch (flipMode) {
	case FLIP_MODE_REAR:
		rotateType = 0; hMirror = 0; break;
	case FLIP_MODE_CEILING_REAR:
		rotateType = 2; hMirror = 0; break;
	case FLIP_MODE_FRONT:
		rotateType = 0; hMirror = 1; break;
	case FLIP_MODE_CEILING_FRONT:
		rotateType = 2; hMirror = 1; break;
	default:
		rotateType = 0; hMirror = 0; break;
	}
	
	InverseTransformKeystone4pByDisplayParams(
		rotateType, hMirror,
		transformedPoints, originalPoints,
		screenWidth, screenHeight);
}

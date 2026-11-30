// aoapps_touch.cpp - the "touch" app controls the SAIDtouch board (with 3xAS7100 and 1xDRV2605L)
/*****************************************************************************
 * Copyright 2026 by ams OSRAM AG                                            *
 * All rights are reserved.                                                  *
 *                                                                           *
 * IMPORTANT - PLEASE READ CAREFULLY BEFORE COPYING, INSTALLING OR USING     *
 * THE SOFTWARE.                                                             *
 *                                                                           *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS       *
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT         *
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS         *
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT  *
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,     *
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT          *
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,     *
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY     *
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT       *
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE     *
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.      *
 *****************************************************************************/
#include <Arduino.h>            // Serial.printf
#include <aoresult.h>           // AORESULT_ASSERT, aoresult_t
#include <aoosp.h>              // aoosp_send_clrerror()
#include <aocmd.h>              // aocmd_cint_isprefix()
#include <aomw.h>               // aomw_topo_numnodes()
#include <aoui32.h>             // aoui32_but_wentdown()
#include <aoapps.h>             // aopriv_mngr_register()


/*
TOUCH - This is one of the stock applications

DESCRIPTION
- Demonstration of the AS7100 Fulcrum sensor via the SAIDtouch demo board.
- AS7100 supports Optical Force Sensing (OFS) and proximity detection.
- The app draws a 'bar' in the current color on the triplets in the OSP chain.
- The two RGB triplets on OSP32 board, the 'palette', always show the current color.
- The left OFS button cycles the current color.
- The left OFS button triggers haptic feedback using DRV2605L (todo).
- The right OFS button maps detected force to the bar in the current color.
- The center sensor is used in proximity mode; it changes the bar from off to 
  low dimmed current color
    COL COL off off off off off off ... palette: current color, bar: off (no force, no prox)
    COL COL col col col col col col ... palette: current color, bar: low (no force, prox detected)
    COL COL Col Col Col Col col col ... palette: current color, bar: partial hi (force applied, prox detected)
- When SAIDtouch board is not present there is in fall-back mode:
  the X and Y buttons still mimic the left and right OFS
- The app has a command interface to enable logging of sensor data.
- The app has a command interface to select the wave form for the haptic element.

BUTTONS
- The X button is an alias for the Left OFS button (cycle color).
- The Y button is an alias for the right OFS button (press with full force).

GOAL
- To show integration of Optical Force Sensing, proximity and haptic for shytech applications
*/


// === Configuration handler (for logging) =====================================
// This application actually has a configuration option: log of AS7100 data


// Bit vector where bit ix (0<=ix<3) is set when sensor ix needs to be logged.
static int aoapps_touch_loglist= 0;
// Which wave to use for the haptic feedback (DRV2605L)
static int aoapps_touch_waveid=AOMW_DRV2605L_WAVEID_SHORTDOUBLECLICK100;
// Which appid do we have in the application manager?
static int aoapps_touch_appix;


static void aoapps_touch_cmd_log_show() {
  if( aoapps_touch_loglist==0 ) {
    Serial.printf("log sensors none\n" );
  } else {
    Serial.printf("log sensors" );
    for( int ix=0; ix<3; ix++ ) {
      if( aoapps_touch_loglist & (1<<ix) ) Serial.printf(" %d",ix );
    }
    Serial.printf("\n");
    delay(1000); // give time to read
  }
}


static void aoapps_touch_cmd_haptic_show() {
  Serial.printf("haptic waveid %d\n", aoapps_touch_waveid );
}


// The id parser; for the "apps config touch (enable|disbale) (0|1|2)*" command
static int aoapps_touch_cmd_ids(int argc, char * argv[] ) {
  // Record which ids are passed as arguments (bit vector)
  int f_ids= 0;
  // Set arg pointer to first id
  int argix= 4;
  // Loop over all args
  while( argix < argc ) {
    if( argv[argix][0]>='0' && argv[argix][0]<='2' && argv[argix][1]=='\0') {
      int id= argv[argix][0] - '0';
      int f_id= 1 << id;
      if( f_ids & f_id ) Serial.printf("WARNING: duplicate id %s\n",argv[argix]);
      f_ids |= f_id;
    } else {
      Serial.printf("ERROR: unknown argument ('%s')\n", argv[argix] );
    }
    argix++;
  }

  return f_ids;
}


// The handler for the "apps config touch" command
static void aoapps_touch_cmd_main( int argc, char * argv[] ) {
  AORESULT_ASSERT( argc>3 );
  if( aocmd_cint_isprefix("show",argv[3]) ) {
    aoapps_touch_cmd_log_show(); 
  } else if( aocmd_cint_isprefix("log",argv[3]) ) {
    aoapps_touch_loglist= aoapps_touch_cmd_ids(argc,argv);
    if( argv[0][0]!='@' ) aoapps_touch_cmd_log_show(); 
  } else if( aocmd_cint_isprefix("haptic",argv[3]) ) {
    if( argc==4 ) {
      aoapps_touch_cmd_haptic_show();
    } else if( argc==5 ) {
      int waveid;
      if( !aocmd_cint_parse_dec(argv[4],&waveid) || waveid<AOMW_DRV2605L_WAVEID_MIN || waveid>AOMW_DRV2605L_WAVEID_MAX ) { 
        Serial.printf("ERROR: 'haptic' expects %d..%d, not '%s'\n",AOMW_DRV2605L_WAVEID_MIN,AOMW_DRV2605L_WAVEID_MAX, argv[4]); return; 
      }
      aoapps_touch_waveid= waveid;
      if( aoapps_touch_appix == aoapps_mngr_app_appix() && aoapps_mngr_app_running() ) {
        aoresult_t result;
        result=aomw_drv2605l_setwaveid(aoapps_touch_waveid);
        if( result!=aoresult_ok ) { Serial.printf("ERROR: failed to set waveid\n"); return; }
        result=aomw_drv2605l_go();
        if( result!=aoresult_ok ) { Serial.printf("ERROR: failed to trigger haptic\n"); return; }
      }
      if( argv[0][0]!='@' ) aoapps_touch_cmd_haptic_show(); 
    } else {
      Serial.printf("ERROR: too many args for haptic\n" );
    }
  } else {
    Serial.printf("ERROR: 'touch' has unknown argument (%s)\n",argv[3] );
  }
}


// The long help text for the "apps config swflag" command.
static const char aoapps_touch_cmd_help[] = 
  "SYNTAX: apps config touch show\n"
  "- shows the log list (the ids of the sensors being logged)\n"
  "SYNTAX: apps config touch log (0|1|2)*\n"
  "- sets the log list (passing no sensor ids, makes logging stop)\n"
  "SYNTAX: apps config touch haptic [ <waveid> ]\n"
  "- without arg shows id of wave used by haptic actuator\n"
  "- with arg sets the id (1..123) and plays once\n"
  "NOTES: sensor id\n"
  "- log format: d#=<data> b#=<baseline> a#=<amplitude> f#=<force>, where\n"
  "  data      = raw data from sensor\n"
  "  baseline  = lowpassfilter(data)\n"
  "  amplitude = data - baseline\n"
  "  force     = min( 0 , amplitude - threshold )\n"
  "- the # suffix corresponds to the sensor id (0=left, 1=center, 2=right)\n"
;


// === Animation ============================================================


// After the command 'apps config touch log' have a look at the amplitude.
// For what we consider a reasonable "hard press", the amplitude is 3000.
// We set that as AOAPPS_TOUCH_FORCEMAX.
#define AOAPPS_TOUCH_FORCEMAX  (3*1000) /* CALIBRATE */


// State of the animation
static int aoapps_touch_colorix;     // 0..AOAPPS_TOUCH_COLORS_COUNT-1


// Is the user's hand in proximity
static int aoapps_touch_prox;        // 0=no


// Prox detection moment in time
static uint32_t aoapps_touch_prox_timems;
// Prox timeout
#define AOAPPS_TOUCH_PROX_TIMEMS 5000


// These are the colors used, in this order. 
#define AOAPPS_TOUCH_COLORS_COUNT 7
static const aomw_topo_rgb_t aoapps_touch_colors[AOAPPS_TOUCH_COLORS_COUNT] = {
  aomw_topo_red,
  aomw_topo_yellow,
  aomw_topo_green,
  aomw_topo_cyan,
  aomw_topo_blue,
  aomw_topo_magenta,
  aomw_topo_white,
};


static aoresult_t aoapps_touch_drawframe(int force) { 
  aoresult_t result;
  // We first map the force to an index in the OSP chain.
  // Note that we skip the first two nodes (index 0 and 1).
  int midtix = map( force,0,AOAPPS_TOUCH_FORCEMAX, 2,aomw_topo_numtriplets() );
  // We do color index 0 and 1 with the selected color full bright
  result= aomw_topo_settriplet( 0x000, &aoapps_touch_colors[aoapps_touch_colorix] ); 
  if( result!=aoresult_ok ) return result;
  result= aomw_topo_settriplet( 0x001, &aoapps_touch_colors[aoapps_touch_colorix] ); 
  if( result!=aoresult_ok ) return result;
  // We draw the gauge in hi or lo
  const aomw_topo_rgb_t * rgb= &aoapps_touch_colors[aoapps_touch_colorix];
  aomw_topo_rgb_t hi = { (uint16_t)(rgb->r/ 2), (uint16_t)(rgb->g/ 2), (uint16_t)(rgb->b/ 2), "hi" };
  aomw_topo_rgb_t lo = { (uint16_t)(rgb->r/32), (uint16_t)(rgb->g/32), (uint16_t)(rgb->b/32), "lo" };
  for( int tix=0x002; tix<aomw_topo_numtriplets(); tix++ ) {
    const aomw_topo_rgb_t * col = tix<midtix ? &hi : ( aoapps_touch_prox ? &lo : &aomw_topo_off );
    result= aomw_topo_settriplet( tix, col ); 
    if( result!=aoresult_ok ) return result;
  }
  
  return aoresult_ok;
}


// === AS7100 data processing ==============================================


// Number of data points processed, before baseline is considered stable
#define AOAPPS_TOUCH_DATACOUNT 40        // Note sample rate is typically 25ms, so this is 1sec


class aoapps_touch_sensor_t {
  private:
    int               _datacount;        // how many data points were added, we need sufficient to have a good baseline (then stops counting)
    int               _baselineperiod;   // weight for low pass filter (the baseline)
    int               _ampthreshold;     // threshold value for amplitude to be registered as a press
  private:          
    void              _dataadd(int data);// add a datapoint
    aomw_as7100mi_t   _driver;           // underlying sensor (driver) // todo private
  public:
    void              datareset(int baselineperiod,int ampthreshold ) { _datacount=0; _baselineperiod= baselineperiod; _ampthreshold= ampthreshold; }
    aoresult_t        driverreset(uint16_t addr, int proxperiod_us, int sampletime_us, int ledcurrent_ua, int againfact );
    aoresult_t        poll(int * added);  // poll sensor for data, and add it via _datadd()
    int               dataavail() { return _datacount>=AOAPPS_TOUCH_DATACOUNT; } // enough data points added, public output fields can be inspected
  public: // ouput
    int               lastdata;          // poll()  : last dataadd()'ed data point
    float             baseline;          // poll()  : low pass filtered data
    int               amplitude;         // poll()  : data - baseline
    int               force;             // poll()  : ( amplitude - _ampthreshold ) max 0
};


// Allocate a data struct (with driver) for each of the AS7100s on SAIDtouch
static aoapps_touch_sensor_t aoapps_touch_sensor[3];


void aoapps_touch_sensor_t::_dataadd(int data) { // Note: raw is 20 bits, int is 32 bits, so 12 bit headroom for mult
  // Record last added data for logging
  lastdata = data;
  
  // If no data's yet, pick first data as baseline
  if( _datacount==0 ) baseline= data;

  // Update baseline
  baseline = ( baseline*(_baselineperiod-1) + data ) / _baselineperiod;

  // Determine if there is a press (force!=0) and quantize force of press
  amplitude= data - baseline; 
  force=  amplitude>_ampthreshold  ?  amplitude-_ampthreshold  :  0; 
  
  // Step _datacount (skipping baseline start)
  _datacount= _datacount+1;
  if( _datacount==0 ) _datacount=AOAPPS_TOUCH_DATACOUNT; // after wrap around, skip baseline stabilization period
}


aoresult_t aoapps_touch_sensor_t::driverreset(uint16_t addr, int proxperiod_us, int sampletime_us, int ledcurrent_ua, int againfact ) {
  aoresult_t result;

  // Could use as7100.init(), but when split in 4 steps, can pick own conf()
  result= _driver.begin(addr,AOMW_AS7100MI_DADDR7_SAIDTOUCH); 
  if( result!=aoresult_ok ) return result;

  result= _driver.reset(); 
  if( result!=aoresult_ok ) return result;

  // proxperiod_us=25000, sampletime_us=2500, ledcurrent_ua=15000, againfact=8
  result= _driver.conf(proxperiod_us, sampletime_us, ledcurrent_ua, againfact);
  if( result!=aoresult_ok ) return result;

  result= _driver.start(); 
  if( result!=aoresult_ok ) return result;

  return aoresult_ok;
}


aoresult_t aoapps_touch_sensor_t::poll(int * added) {
  *added= 0;
  // Is there data in the AS7100 fifo?
  int avail;
  aoresult_t result= _driver.data_avail(&avail); 
  if( result!=aoresult_ok ) return result;
  if( avail==0 ) return result;

  // Yes: get the data from the AS7100 fifo
  int data;
  result= _driver.data_get(&data);
  if( result!=aoresult_ok ) return result;

  // Feed to data processing object
  _dataadd(data);
  *added= 1;

  // Check for saturation now and then
  uint8_t sat;
  if( _datacount % 512 == 0 ) { // every 12.8 sec
    result= _driver.statussat_get(&sat);
    if( result!=aoresult_ok ) return result;
    if( sat&0x3f ) { // ignore upper 2 bits (temperature)
      Serial.printf("AS700 on SAID %03x saturates (flags %02x) - reduce sampletime, ledcurrent, gain\n",_driver.addr(),sat);
      // return aoresult_dev_wrongval; // do not abort demo, hope for the best
    }
  }    
  
  return aoresult_ok;
}


// === AS7100's as button ===================================================

#define AOAPPS_TOUCH_BUT(n)  (1<<(n))

#define AOAPPS_TOUCH_BUT0 AOAPPS_TOUCH_BUT(0) // left AS7100 (color select)
#define AOAPPS_TOUCH_BUT1 AOAPPS_TOUCH_BUT(1) // center AS7100 (prox)
#define AOAPPS_TOUCH_BUT2 AOAPPS_TOUCH_BUT(2) // right AS7100 (force to gauge)


#define AOAPPS_TOUCH_BUT_DEBOUNCE_MS 50
static uint32_t aoapps_touch_but_last_ms;
static int      aoapps_touch_but_curstate;
static int      aoapps_touch_but_prevstate;


static aoresult_t aoapps_touch_but_poll() {
  // Copy previous state (so that only a single wentxxx happens)
  aoapps_touch_but_prevstate= aoapps_touch_but_curstate;

  // Skip if still in "contact bounce time"
  if( millis()-aoapps_touch_but_last_ms < AOAPPS_TOUCH_BUT_DEBOUNCE_MS ) return aoresult_ok;

  // Get new state of sensors
  aoapps_touch_but_curstate= 0;
  for( int ix=0; ix<3; ix++ ) {
    if( aoapps_touch_sensor[ix].dataavail() && aoapps_touch_sensor[ix].force ) 
      aoapps_touch_but_curstate |= AOAPPS_TOUCH_BUT(ix);
  }
  // if( aoapps_touch_but_prevstate!=aoapps_touch_but_curstate ) Serial.printf("but %02x\n",aoapps_touch_but_curstate);

  // Record new capture time
  aoapps_touch_but_last_ms= millis();

  return aoresult_ok;
}


static int aoapps_touch_but_wentdown(int but) {
  return ~aoapps_touch_but_prevstate & aoapps_touch_but_curstate & but;
}


static void aoapps_touch_but_init() {
  aoapps_touch_but_last_ms= millis();
  aoapps_touch_but_curstate= 0;
  aoapps_touch_but_prevstate= 0;
}


// === Top-level state machine ==============================================


// Is there an SAIDtouch board in the chain
static int aoapps_touch_present;  


// The application manager entry point (start)
static aoresult_t aoapps_touch_start() {
  aoresult_t result;

  // Assume SAIDtouch is not present (var is set below, but there are returns for errors)
  aoapps_touch_present=0;     

  // Is there an AS7100 sensor in the OSP chain?
  uint16_t addr0;
  result= aomw_topo_i2cfind( AOMW_AS7100MI_DADDR7_SAIDTOUCH, &addr0 );
  if( result!=aoresult_ok && result!=aoresult_dev_noi2cdev ) return result;
  // Are there 3 AS7100 sensors and 1 haptic in the OSP chain?
  if( result==aoresult_ok ) {
    // AS7100 nr 0, left, color select
    aoapps_touch_sensor[0].datareset(512,500); // 500 is amplitude for lightest press /* CALIBRATE */
    result= aoapps_touch_sensor[0].driverreset(addr0+0,25000,2500, 15000,2); /* CALIBRATE */
    if( result!=aoresult_ok ) return result;

    // AS7100 nr 1, center, proximity
    aoapps_touch_sensor[1].datareset(256,40); // 40 is amplitude for ~50 cm /* CALIBRATE */
    result= aoapps_touch_sensor[1].driverreset(addr0+1,25000,2500, 250000,8); // ired full power /* CALIBRATE */
    if( result!=aoresult_ok ) return result;

    // AS7100 nr 2, right, force gauge
    aoapps_touch_sensor[2].datareset(512,500); // 500 is amplitude for lightest press /* CALIBRATE */
    result= aoapps_touch_sensor[2].driverreset(addr0+2,25000,2500, 15000,2); /* CALIBRATE */
    if( result!=aoresult_ok ) return result;

    // Haptic driver
    result=aomw_drv2605l_init(addr0+1);
    if( result!=aoresult_ok ) return result;
    result= aomw_drv2605l_setwaveid(aoapps_touch_waveid); // buzz
    if( result!=aoresult_ok ) return result;

    // Flag that SAIDtouch was successfully setup
    aoapps_touch_present= 1;
    Serial.printf("touch: using OFS sensor %02X on SAIDs %03X %03X %03X, haptic on %03X\n",AOMW_AS7100MI_DADDR7_SAIDTOUCH,addr0,addr0+1,addr0+2,addr0+1);
  } else {
    Serial.printf("touch: no SAIDtoch board found, running in fall-back mode (use X and Y)\n");
  }

  // Init but, ie AS7100[0]
  aoapps_touch_but_init();  
  
  // Draw initial frame
  aoapps_touch_colorix= 1; // don't start with red, that could be confused with the error led.
  aoapps_touch_prox= 0; // no hand is prox
  result= aoapps_touch_drawframe(0);
  if( result!=aoresult_ok ) return result;

  return aoresult_ok;
}


// The application manager entry point (step)
static aoresult_t aoapps_touch_step() {
  int drawrequest=0;
  aoresult_t result;

  if( aoapps_touch_present ) {
    // Read and check AS7100 sensors

    // Get AS7100 data and process
    for( int ix=0; ix<3; ix++ ) {
      int added;
      result= aoapps_touch_sensor[ix].poll(&added);
      if( result!=aoresult_ok ) return result;
      if( added ) drawrequest= 1; // New data arrived: we need a redraw
    }

    // Convert touch sensors to buttons
    result= aoapps_touch_but_poll();
    if( result!=aoresult_ok ) return result;
    
    // Button 0 (left A7100) cycles color
    if( aoapps_touch_but_wentdown( AOAPPS_TOUCH_BUT0 ) ) {
      aoapps_touch_colorix= ( aoapps_touch_colorix+1) % AOAPPS_TOUCH_COLORS_COUNT;
      drawrequest= 1; // New color selected: we need a redraw
      // Feedback via haptic
      result=aomw_drv2605l_go();
      if( result!=aoresult_ok ) return result;
    }

    // Button 1 (center AS7100) detects prox
    if( aoapps_touch_but_wentdown( AOAPPS_TOUCH_BUT1 ) ) {
      aoapps_touch_prox= 1;
      aoapps_touch_prox_timems= millis();
      drawrequest= 1; // Hand in proximity: we need a redraw
    }

    // Prolong touch prox mode if there was interaction
    if( aoapps_touch_prox && aoapps_touch_but_wentdown( AOAPPS_TOUCH_BUT0 | AOAPPS_TOUCH_BUT2 ) ) {
      aoapps_touch_prox_timems= millis();
    }

    // Quit prox after timout
    if( aoapps_touch_prox && millis()-aoapps_touch_prox_timems>AOAPPS_TOUCH_PROX_TIMEMS ) {
      aoapps_touch_prox= 0;
      drawrequest= 1; // proximity time-out: we need a redraw
    }

    // Log
    if( drawrequest ) { 
      if( aoapps_touch_loglist & (1<<0) ) {
        Serial.printf("d0:%d b0:%.0f a0:%d f0:%d ", aoapps_touch_sensor[0].lastdata, aoapps_touch_sensor[0].baseline, aoapps_touch_sensor[0].amplitude, aoapps_touch_sensor[0].force );
      }
      if( aoapps_touch_loglist & (1<<1) ) {
        Serial.printf("d1:%d b1:%.0f a1:%d f1:%d ", aoapps_touch_sensor[1].lastdata, aoapps_touch_sensor[1].baseline, aoapps_touch_sensor[1].amplitude, aoapps_touch_sensor[1].force );
      }
      if( aoapps_touch_loglist & (1<<2) ) {
        Serial.printf("d2:%d b2:%.0f a2:%d f2:%d ", aoapps_touch_sensor[2].lastdata, aoapps_touch_sensor[2].baseline, aoapps_touch_sensor[2].amplitude, aoapps_touch_sensor[2].force );
      }
      if( aoapps_touch_loglist ) {
        Serial.printf("\n");
      }
    }
  }

  // X button steps color
  if( aoui32_but_wentdown(AOUI32_BUT_X) ) {
    aoapps_touch_colorix= ( aoapps_touch_colorix+1) % AOAPPS_TOUCH_COLORS_COUNT;
    drawrequest= 1; // New color selected: we need a redraw
  }

  // What is the force we need to draw (comes from sensor 2)
  int force= 0;
  if( aoapps_touch_present && aoapps_touch_sensor[2].dataavail() ) force= aoapps_touch_sensor[2].force;

  // Y button forces gauge to max
  if( aoui32_but_isdown(AOUI32_BUT_Y) ) {
    force= AOAPPS_TOUCH_FORCEMAX;
    drawrequest= 1; // Force gauge max: we need a redraw
  }
  if( aoui32_but_wentup(AOUI32_BUT_Y) ) {
    drawrequest= 1; // Undo gauge max: we need a redraw
  }
  
  // Draw next frame, if there is a request
  if( drawrequest ) {
    result= aoapps_touch_drawframe(force);
    if( result!=aoresult_ok ) return result;
  }
  
  // return success
  return aoresult_ok;
}


// The application manager entry point (stop)
static void aoapps_touch_stop() {
  // nothing to do
}


// === Public ===============================================================


/*!
    @brief  Registers the touch app with the app manager.
    @note   This app continuously reads out the OFS sensors and animates 
            the OSP chain depending on the force of the touch.
    @note   This app is written for the SAIDtouch demo board. 
    @note   The app uses the X and Y button on OSP32 as "aliases" for the
            left and right OFS buttons. If the app does not detect the 
            SAIDtouch board, those buttons still work.
*/
void aoapps_touch_register() {
  aoapps_touch_appix=aoapps_mngr_register("touch", "OFS Touch", "color", "force",
    AOAPPS_MNGR_FLAGS_WITHTOPO | AOAPPS_MNGR_FLAGS_WITHREPAIR,
    aoapps_touch_start, aoapps_touch_step, aoapps_touch_stop,
    aoapps_touch_cmd_main, aoapps_touch_cmd_help );
}


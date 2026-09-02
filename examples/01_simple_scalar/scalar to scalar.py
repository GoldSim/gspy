import traceback
import gspy


def process_data(*args):
    """
    Receives a single temperature scalar (in °C), multiplies it by 2.0,
    and returns the resulting depth scalar (in mm).
    """
    try:
        # 1. Unpack input scalar (temperature in °C)
        input_scalar = args[0]

        # Check condition and write a WARNING message to the log
        if input_scalar < 0:
            gspy.log(f"Input temperature is negative: {input_scalar} °C. Proceeding with calculation.", 1)
        
        # 2. Perform calculation
        result_scalar = input_scalar * 2.0
        
        gspy.log(f"Python received temperature: {input_scalar} °C, returning depth: {result_scalar} mm", 3)
        
        # 3. Return the result as a tuple
        return (result_scalar,)

    except Exception as e:
        err_msg = traceback.format_exc()
        gspy.log(f"Error in process_data: {err_msg}", 0)
        gspy.error(f"Fatal error in process_data: {str(e)}")
        return (0.0,)
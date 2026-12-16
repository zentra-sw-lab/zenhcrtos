cflags-y += -Wno-error=format= -Wno-error=int-conversion -Wno-error=sign-compare
cflags-y += -I$(src)/inc
# cflags-y += -O0 -g -DDEBUG 
# cflags-y += -DDEBUG 
cflags-y += -O3


umtp_responder-y = src/fs_handles_db.o  \
					src/logs_out.o  \
					src/mtp.o \
					src/mtp_constant_strings.o \
					src/mtp_helpers.o \
					src/mtp_support_def.o \
					src/usb_gadget.o \
					src/inotify.o \
					src/msgqueue_hcrtos.o \
					src/mtp_cfg.o \
					src/mtp_datasets.o \
					src/mtp_properties.o \
					src/umtprd.o \
					src/usbstring.o \
					src/mtp_operations/mtp_op_begineditobject.o    		src/mtp_operations/mtp_op_getdevicepropvalue.o  \
					src/mtp_operations/mtp_op_getobjectpropssupported.o src/mtp_operations/mtp_op_opensession.o \
					src/mtp_operations/mtp_op_closesession.o       		src/mtp_operations/mtp_op_getobject.o \
					src/mtp_operations/mtp_op_getobjectpropvalue.o      src/mtp_operations/mtp_op_sendobject.o	\
					src/mtp_operations/mtp_op_deleteobject.o       		src/mtp_operations/mtp_op_getobjecthandles.o \
					src/mtp_operations/mtp_op_getobjectreferences.o     src/mtp_operations/mtp_op_sendobjectinfo.o \
					src/mtp_operations/mtp_op_endeditobject.o      		src/mtp_operations/mtp_op_getobjectinfo.o \
					src/mtp_operations/mtp_op_getpartialobject.o        src/mtp_operations/mtp_op_setobjectpropvalue.o \
					src/mtp_operations/mtp_op_getdeviceinfos.o     		src/mtp_operations/mtp_op_getobjectpropdesc.o  \
					src/mtp_operations/mtp_op_getstorageids.o           src/mtp_operations/mtp_ops_helpers.o \
					src/mtp_operations/mtp_op_getdevicepropdesc.o  		src/mtp_operations/mtp_op_getobjectproplist.o \
					src/mtp_operations/mtp_op_getstorageinfo.o          src/mtp_operations/mtp_op_truncateobject.o

obj-y += umtp_responder.o

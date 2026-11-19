#ifndef APP_CARD_MODE_H
#define APP_CARD_MODE_H

#define APP_CARD_MODE_BLOB_HAMMING     (1U)
#define APP_CARD_MODE_BLOB_CLASSIFIER  (2U)
#define APP_CARD_MODE_YOLO_CLASSIFIER  (3U)

/* Select one card-recognition pipeline here. */
#ifndef APP_CARD_MODE
#define APP_CARD_MODE APP_CARD_MODE_BLOB_CLASSIFIER
#endif

#if (APP_CARD_MODE != APP_CARD_MODE_BLOB_HAMMING) && \
    (APP_CARD_MODE != APP_CARD_MODE_BLOB_CLASSIFIER) && \
    (APP_CARD_MODE != APP_CARD_MODE_YOLO_CLASSIFIER)
#error "APP_CARD_MODE must select one of the three supported pipelines"
#endif

#define APP_CARD_USE_BLOB_LOCALIZER \
    ((APP_CARD_MODE == APP_CARD_MODE_BLOB_HAMMING) || \
     (APP_CARD_MODE == APP_CARD_MODE_BLOB_CLASSIFIER))

#define APP_CARD_USE_YOLO_LOCALIZER \
    (APP_CARD_MODE == APP_CARD_MODE_YOLO_CLASSIFIER)

#define APP_CARD_USE_HAMMING_CLASSIFIER \
    (APP_CARD_MODE == APP_CARD_MODE_BLOB_HAMMING)

#define APP_CARD_USE_NEURAL_CLASSIFIER \
    ((APP_CARD_MODE == APP_CARD_MODE_BLOB_CLASSIFIER) || \
     (APP_CARD_MODE == APP_CARD_MODE_YOLO_CLASSIFIER))

/* Q15 confidence threshold used when selecting a YOLO card box. */
#define APP_CARD_YOLO_MIN_SCORE_Q15 (19660U)

/* The classifier returns a fast-sigmoid mapping of the top-1/top-2 margin. */
#define APP_CARD_CLASSIFIER_MIN_SCORE_Q15 (19000U)

#endif

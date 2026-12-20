(define-syntax step
  (syntax-rules ()
    ((step counter next)
     (begin
       (set! counter (+ counter 1))
       next))))

(define self-steps 0)
(define mutual-steps 0)

(define (countdown n)
  (if (= n 0)
      'done
      (step self-steps (countdown (- n 1)))))

(define (alternate n)
  (letrec ((even-step (lambda (remaining)
                        (if (= remaining 0)
                            'even
                            (step mutual-steps (odd-step (- remaining 1))))))
           (odd-step (lambda (remaining)
                       (if (= remaining 0)
                           'odd
                           (step mutual-steps (even-step (- remaining 1)))))))
    (even-step n)))

(define (check-tail-calls n)
  (set! self-steps 0)
  (set! mutual-steps 0)
  (let ((self-result (countdown n))
        (mutual-result (alternate n)))
    (list self-result self-steps mutual-result mutual-steps)))
